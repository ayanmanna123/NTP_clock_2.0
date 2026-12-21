#ifndef GAME_RENDERER_H
#define GAME_RENDERER_H

#include <Arduino.h>
#include <math.h>
#include "GameState.h"

// =======================================================================
// GameRenderer: Isolated 16x8 Renderer for Panels 0..1 (cols 0..15)
//   - NEVER modifies scr[16..63] (clock Panels 2..7)
//   - Uses refreshPanelRange(0, 1) so clock panels only receive CMD_NOOP
//   - Row mapping (matches ROTATE 90 in max7219.h & buckets.h):
//       bit 0 (0x01) = top row (y = 0)
//       bit 7 (0x80) = bottom row (y = 7)
// =======================================================================
class GameRenderer {
public:
  GameRenderer() {}

  void clearArea(byte *screenBuf) const {
    for (int x = 0; x < GAME_WIDTH; x++) {
      screenBuf[GAME_PANEL_START * 8 + x] = 0;
    }
  }

  void setPixel(byte *screenBuf, int x, int y, bool on = true) const {
    if (x < 0 || x >= GAME_WIDTH || y < 0 || y >= GAME_HEIGHT) return;
    int idx = GAME_PANEL_START * 8 + x;
    if (on) screenBuf[idx] |= (byte)(1 << y);
    else    screenBuf[idx] &= (byte)~(1 << y);
  }

  void drawPaddle(byte *screenBuf, int paddleDrawX, int paddleY, int width) const {
    for (int i = 0; i < width; i++) {
      setPixel(screenBuf, paddleDrawX + i, paddleY, true);
    }
  }

  // Draw a compact 3x8 digit strictly clipped inside the 16x8 game arena
  void drawTinyDigit(byte *screenBuf, int digit, int col, const uint8_t *fontData) const {
    if (digit < 0 || digit > 9) return;
    int len = pgm_read_byte(fontData);
    int w = pgm_read_byte(fontData + 1 + digit * len);
    for (int i = 0; i < w; i++) {
      int x = col + i;
      if (x >= 0 && x < GAME_WIDTH) {
        byte v = pgm_read_byte(fontData + 1 + digit * len + 1 + i);
        screenBuf[GAME_PANEL_START * 8 + x] = v;
      }
    }
  }

  // Draw an integer centered on Panels 0..1 using dig3x8 (up to 4 digits)
  void drawCenteredNumber(byte *screenBuf, int number, const uint8_t *fontData) const {
    if (number < 0) number = 0;
    if (number > 999) number = 999;

    int digits[4];
    int count = 0;
    if (number == 0) {
      digits[count++] = 0;
    } else {
      int tmp = number;
      while (tmp > 0 && count < 4) {
        digits[count++] = tmp % 10;
        tmp /= 10;
      }
    }

    int len = pgm_read_byte(fontData);
    int totalW = 0;
    for (int i = count - 1; i >= 0; i--) {
      totalW += pgm_read_byte(fontData + 1 + digits[i] * len) + 1;
    }
    if (totalW > 0) totalW--;

    int col = (GAME_WIDTH - totalW) / 2;
    for (int i = count - 1; i >= 0; i--) {
      drawTinyDigit(screenBuf, digits[i], col, fontData);
      col += pgm_read_byte(fontData + 1 + digits[i] * len) + 1;
    }
  }

  // Idle READY state (waiting for Start) or 3-2-1 countdown animation
  void renderReady(byte *screenBuf,
                   bool countdownActive,
                   unsigned long countdownElapsedMs,
                   unsigned long countdownTotalMs,
                   int ballX, int ballY,
                   int paddleDrawX, int paddleY, int paddleWidth,
                   const uint8_t *digitFont) const {
    clearArea(screenBuf);
    drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);

    if (!countdownActive) {
      // Calm attract frame: pulsing corner guide dots + hovering ball
      setPixel(screenBuf, ballX, ballY, true);
      if (((millis() / 450UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    } else {
      // 3 -> 2 -> 1 countdown centered slightly left/right on the 16x8 arena
      unsigned long stepMs = countdownTotalMs / 3UL;
      if (stepMs < 1UL) stepMs = 1UL;
      int num = 3 - (int)(countdownElapsedMs / stepMs);
      if (num < 1) num = 1;
      if (num > 3) num = 3;

      // Shrink/blink dot frame around countdown digit
      unsigned long inStep = countdownElapsedMs % stepMs;
      if (inStep < stepMs - 80UL) {
        drawCenteredNumber(screenBuf, num, digitFont);
      }
      // Keep bottom paddle cleanly visible under countdown
      clearRow(screenBuf, paddleY);
      drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    }

    flushGamePanels();
  }

  // Active gameplay frame: ultra-clean so only the real ball & paddle are lit
  void renderPlaying(byte *screenBuf,
                     int ballX, int ballY,
                     int paddleDrawX, int paddleY, int paddleWidth,
                     unsigned long hitAnimAgeMs,
                     unsigned long wallAnimAgeMs,
                     int score,
                     bool milestoneBurst) const {
    (void)wallAnimAgeMs;
    (void)score;
    clearArea(screenBuf);

    // Subtle bottom corner tick flash for 100ms on paddle catch (never near the ball)
    if (hitAnimAgeMs < 100UL) {
      setPixel(screenBuf, 0, paddleY, true);
      setPixel(screenBuf, GAME_WIDTH - 1, paddleY, true);
      if (milestoneBurst) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    // Crisp 3-LED paddle on bottom row & single-LED ball
    drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    setPixel(screenBuf, ballX, ballY, true);

    flushGamePanels();
  }

  // Clean Game Over sequence: flash -> score bar -> static numeric score (NO fake paddle!)
  void renderGameOver(byte *screenBuf,
                      int score,
                      int bestScore,
                      unsigned long elapsedMs,
                      const uint8_t *digitFont) const {
    clearArea(screenBuf);

    if (elapsedMs < 450UL) {
      // Phase 1: Bottom row flashes twice on miss
      if (((elapsedMs / 110UL) & 1UL) == 0UL) {
        for (int x = 0; x < GAME_WIDTH; x++) {
          setPixel(screenBuf, x, GAME_HEIGHT - 1, true);
        }
      }
    } else if (elapsedMs < 1100UL) {
      // Phase 2: Expanding score tally LED bar (up to 16 LEDs across width)
      int filled = score;
      if (filled > GAME_WIDTH) filled = GAME_WIDTH;
      int progress = (int)(((elapsedMs - 450UL) * (unsigned long)(filled + 1)) / 550UL);
      if (progress > filled) progress = filled;
      for (int x = 0; x < progress; x++) {
        setPixel(screenBuf, x, GAME_HEIGHT - 1, true);
      }
    } else {
      // Phase 3: Crisp numeric score centered on Panels 0..1 (static, clear)
      drawCenteredNumber(screenBuf, score, digitFont);
      if (score > 0 && score >= bestScore && ((elapsedMs / 350UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    flushGamePanels();
  }

  // Short horizontal curtain wipe when restarting
  void renderRestart(byte *screenBuf, unsigned long elapsedMs, unsigned long totalMs) const {
    clearArea(screenBuf);
    if (totalMs < 1UL) totalMs = 1UL;
    int col = (int)((elapsedMs * GAME_WIDTH) / totalMs);
    if (col >= GAME_WIDTH) col = GAME_WIDTH - 1;
    for (int y = 0; y < GAME_HEIGHT; y++) {
      setPixel(screenBuf, col, y, true);
      if (col > 0 && ((y + col) & 1) == 0) {
        setPixel(screenBuf, col - 1, y, true);
      }
    }
    flushGamePanels();
  }

  // Push ONLY Panels 0..1 to the MAX7219 chain (Panels 2..7 get CMD_NOOP)
  void flushGamePanels() const {
    refreshPanelRange(GAME_PANEL_START, GAME_PANEL_START + GAME_PANEL_COUNT - 1);
  }

private:
  void clearRow(byte *screenBuf, int y) const {
    if (y < 0 || y >= GAME_HEIGHT) return;
    byte invMask = (byte)~(1 << y);
    for (int x = 0; x < GAME_WIDTH; x++) {
      screenBuf[GAME_PANEL_START * 8 + x] &= invMask;
    }
  }
};

#endif // GAME_RENDERER_H
