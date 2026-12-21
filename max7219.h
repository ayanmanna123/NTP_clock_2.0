// MAX7219 functions by Pawel A. Hernik
// 2016.12.10 updated for rotated LED Martices, define ROTATE below (0,90 or 270)
// Hardware SPI fast-path added for smooth 4-stage bucket PWM on ESP32-C3

#if defined(ESP32)
#include <SPI.h>
static SPISettings max7219SpiSettings(8000000, MSBFIRST, SPI_MODE0);
static bool max7219UseHwSpi = false;
#endif

// MAX7219 commands:
#define CMD_NOOP   0
#define CMD_DIGIT0 1
#define CMD_DIGIT1 2
#define CMD_DIGIT2 3
#define CMD_DIGIT3 4
#define CMD_DIGIT4 5
#define CMD_DIGIT5 6
#define CMD_DIGIT6 7
#define CMD_DIGIT7 8
#define CMD_DECODEMODE  9
#define CMD_INTENSITY   10
#define CMD_SCANLIMIT   11
#define CMD_SHUTDOWN    12
#define CMD_DISPLAYTEST 15

byte scr[NUM_MAX*8 + 8]; // +8 for scrolled char

inline void max7219WriteByte(byte val) {
#if defined(ESP32)
  if (max7219UseHwSpi) {
    SPI.transfer(val);
    return;
  }
#endif
  shiftOut(DIN_PIN, CLK_PIN, MSBFIRST, val);
}

inline void max7219BeginTx() {
#if defined(ESP32)
  if (max7219UseHwSpi) {
    SPI.beginTransaction(max7219SpiSettings);
  }
#endif
  digitalWrite(CS_PIN, LOW);
}

inline void max7219EndTx() {
  digitalWrite(CS_PIN, HIGH);
#if defined(ESP32)
  if (max7219UseHwSpi) {
    SPI.endTransaction();
  }
#endif
}

void sendCmd(int addr, byte cmd, byte data)
{
  max7219BeginTx();
  for (int i = NUM_MAX-1; i>=0; i--) {
    max7219WriteByte(i==addr ? cmd : 0);
    max7219WriteByte(i==addr ? data : 0);
  }
  max7219EndTx();
}

void sendCmdAll(byte cmd, byte data)
{
  max7219BeginTx();
  for (int i = NUM_MAX-1; i>=0; i--) {
    max7219WriteByte(cmd);
    max7219WriteByte(data);
  }
  max7219EndTx();
}

void refresh(int addr) {
  for (int i = 0; i < 8; i++)
    sendCmd(addr, i + CMD_DIGIT0, scr[addr * 8 + i]);
}

void refreshAllRot270() {
  byte mask = 0x01;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for(int i=NUM_MAX-1; i>=0; i--) {
      byte bt = 0;
      for(int b=0; b<8; b++) {
        bt<<=1;
        if(scr[i * 8 + b] & mask) bt|=0x01;
      }
      max7219WriteByte(CMD_DIGIT0 + c);
      max7219WriteByte(bt);
    }
    max7219EndTx();
    mask<<=1;
  }
}

void refreshAllRot90() {
  byte mask = 0x80;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for(int i=NUM_MAX-1; i>=0; i--) {
      byte bt = 0;
      for(int b=0; b<8; b++) {
        bt>>=1;
        if(scr[i * 8 + b] & mask) bt|=0x80;
      }
      max7219WriteByte(CMD_DIGIT0 + c);
      max7219WriteByte(bt);
    }
    max7219EndTx();
    mask>>=1;
  }
}

#define ROTATE 90

// Ultra-fast refresh for ONLY Panel 0 (left bucket) and Panel NUM_MAX-1 (right bucket).
// Sends CMD_NOOP to all 6 middle clock panels (1..6) so digits are untouched during PWM.
void refreshBucketsOnly() {
#if ROTATE==270
  byte mask = 0x01;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i == 0 || i == NUM_MAX - 1) {
        byte bt = 0;
        for (int b = 0; b < 8; b++) {
          bt <<= 1;
          if (scr[i * 8 + b] & mask) bt |= 0x01;
        }
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(bt);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
    mask <<= 1;
  }
#elif ROTATE==90
  byte mask = 0x80;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i == 0 || i == NUM_MAX - 1) {
        byte bt = 0;
        for (int b = 0; b < 8; b++) {
          bt >>= 1;
          if (scr[i * 8 + b] & mask) bt |= 0x80;
        }
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(bt);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
    mask >>= 1;
  }
#else
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i == 0 || i == NUM_MAX - 1) {
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(scr[i * 8 + c]);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
  }
#endif
}

// Ultra-fast refresh for ONLY a contiguous panel range [firstPanel..lastPanel].
// Sends CMD_NOOP to all other panels so their displayed contents are untouched.
void refreshPanelRange(int firstPanel, int lastPanel) {
  if (firstPanel < 0) firstPanel = 0;
  if (lastPanel >= NUM_MAX) lastPanel = NUM_MAX - 1;
  if (firstPanel > lastPanel) return;

#if ROTATE==270
  byte mask = 0x01;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i >= firstPanel && i <= lastPanel) {
        byte bt = 0;
        for (int b = 0; b < 8; b++) {
          bt <<= 1;
          if (scr[i * 8 + b] & mask) bt |= 0x01;
        }
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(bt);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
    mask <<= 1;
  }
#elif ROTATE==90
  byte mask = 0x80;
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i >= firstPanel && i <= lastPanel) {
        byte bt = 0;
        for (int b = 0; b < 8; b++) {
          bt >>= 1;
          if (scr[i * 8 + b] & mask) bt |= 0x80;
        }
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(bt);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
    mask >>= 1;
  }
#else
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for (int i = NUM_MAX-1; i >= 0; i--) {
      if (i >= firstPanel && i <= lastPanel) {
        max7219WriteByte(CMD_DIGIT0 + c);
        max7219WriteByte(scr[i * 8 + c]);
      } else {
        max7219WriteByte(CMD_NOOP);
        max7219WriteByte(0);
      }
    }
    max7219EndTx();
  }
#endif
}

// Clear only a contiguous panel range in scr[] without disturbing other panels.
void clrPanelRange(int firstPanel, int lastPanel) {
  if (firstPanel < 0) firstPanel = 0;
  if (lastPanel >= NUM_MAX) lastPanel = NUM_MAX - 1;
  for (int i = firstPanel * 8; i < (lastPanel + 1) * 8; i++) {
    scr[i] = 0;
  }
}

void refreshAll() {
#if ROTATE==270
  refreshAllRot270();
#elif ROTATE==90
  refreshAllRot90();
#else
  for (int c = 0; c < 8; c++) {
    max7219BeginTx();
    for(int i=NUM_MAX-1; i>=0; i--) {
      max7219WriteByte(CMD_DIGIT0 + c);
      max7219WriteByte(scr[i * 8 + c]);
    }
    max7219EndTx();
  }
#endif
}


void clr()
{
  for (int i = 0; i < NUM_MAX*8; i++) scr[i] = 0;
}

void fillAll()
{
  for (int i = 0; i < NUM_MAX*8; i++) scr[i] = 0xFF;
}

void fillLamp(int coveragePct)
{
  if (coveragePct <= 0) {
    clr();
    return;
  }
  if (coveragePct >= 100) {
    fillAll();
    return;
  }
  int totalCols = NUM_MAX * 8;
  int activeCols = (totalCols * coveragePct + 50) / 100;
  if (activeCols < 1) activeCols = 1;
  if (activeCols > totalCols) activeCols = totalCols;
  int startCol = (totalCols - activeCols) / 2;
  int endCol = startCol + activeCols;

  for (int i = 0; i < totalCols; i++) {
    scr[i] = (i >= startCol && i < endCol) ? 0xFF : 0x00;
  }
}

void scrollLeft()
{
  for(int i=0; i < NUM_MAX*8+7; i++) scr[i] = scr[i+1];
  scr[NUM_MAX*8+7] = 0;
}

void invert()
{
  for (int i = 0; i < NUM_MAX*8; i++) scr[i] = ~scr[i];
}

void initMAX7219()
{
  pinMode(DIN_PIN, OUTPUT);
  pinMode(CLK_PIN, OUTPUT);
  pinMode(CS_PIN, OUTPUT);
  digitalWrite(CS_PIN, HIGH);
#if defined(ESP32)
  SPI.begin(CLK_PIN, -1, DIN_PIN, -1);
  max7219UseHwSpi = true;
#endif
  sendCmdAll(CMD_DISPLAYTEST, 0);
  sendCmdAll(CMD_SCANLIMIT, 7);
  sendCmdAll(CMD_DECODEMODE, 0);
  sendCmdAll(CMD_INTENSITY, 0); // minimum brightness
  sendCmdAll(CMD_SHUTDOWN, 0);
  clr();
  refreshAll();
}

void deinitMAX7219SPI()
{
#if defined(ESP32)
  if (max7219UseHwSpi) {
    SPI.end();
    max7219UseHwSpi = false;
  }
#endif
  pinMode(DIN_PIN, OUTPUT);
  pinMode(CLK_PIN, OUTPUT);
  pinMode(CS_PIN, OUTPUT);
}
