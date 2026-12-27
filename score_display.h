#ifndef SCORE_DISPLAY_H
#define SCORE_DISPLAY_H

#include <Arduino.h>

// =======================================================================
// Independent Run Catch Tracker & Split-Digit Score Animator
//
// Completely decoupled from game physics, RL training, and stage logic:
//   - RunCatchTracker only observes catch counts and run start/end events
//     so stage-level resets (score = 0 on win) never erase total catches.
//   - SplitScoreAnimator renders any non-negative integer (no 999 clamp)
//     one full-size dig6x8 digit at a time, most significant digit first:
//       1. Enter: top half (r0..3) slides down + bottom half (r4..7) slides up
//       2. Hold:  assembled full digit
//       3. Exit:  left half slides left + right half slides right
//       4. Gap:   brief blank pause before next digit
// =======================================================================

struct ScoreAnimConfig {
  unsigned long flashMs     = 180UL; // Brief intro flash before first digit
  unsigned long enterMs     = 120UL; // Fast vertical join (3 steps × 40ms)
  unsigned long holdMs      = 780UL; // Longer full assembled digit hold
  unsigned long exitStepMs  = 18UL;  // Fast horizontal split (8 steps × 18ms = 144ms)
  unsigned long digitGapMs  = 50UL;  // Short blank pause between digits
};

class RunCatchTracker {
public:
  RunCatchTracker() {}

  void resetAll() {
    runCatches = 0;
    lastRunCatches = 0;
  }

  void onRunStart() {
    runCatches = 0;
  }

  void onCatch(int count) {
    if (count > 0) {
      runCatches += count;
      lastRunCatches = runCatches;
    }
  }

  void onRunEnd() {
    lastRunCatches = runCatches;
  }

  int getRunCatches() const     { return runCatches; }
  int getLastRunCatches() const { return lastRunCatches; }

private:
  int runCatches     = 0;
  int lastRunCatches = 0;
};

class SplitScoreAnimator {
public:
  ScoreAnimConfig cfg;

  SplitScoreAnimator(int width = 16, int height = 8)
      : areaWidth(width), areaHeight(height) {}

  static int countDigits(int number) {
    if (number <= 0) return 1;
    int count = 0;
    while (number > 0) {
      number /= 10;
      count++;
    }
    return count;
  }

  static int extractDigitsMSB(int number, int *outDigits, int maxDigits) {
    if (maxDigits <= 0) return 0;
    if (number <= 0) {
      outDigits[0] = 0;
      return 1;
    }
    int tmpDigits[12];
    int n = 0;
    while (number > 0 && n < 12) {
      tmpDigits[n++] = number % 10;
      number /= 10;
    }
    int outCount = (n < maxDigits) ? n : maxDigits;
    for (int i = 0; i < outCount; i++) {
      outDigits[i] = tmpDigits[n - 1 - i];
    }
    return outCount;
  }

  unsigned long getExitDurationMs() const {
    return cfg.exitStepMs * 8UL;
  }

  unsigned long getPerDigitDurationMs() const {
    return cfg.enterMs + cfg.holdMs + getExitDurationMs() + cfg.digitGapMs;
  }

  unsigned long getTotalDurationMs(int number) const {
    int digits = countDigits(number);
    return cfg.flashMs + (unsigned long)digits * getPerDigitDurationMs();
  }

  // Renders the current animation frame solely inside [panelStartCol .. panelStartCol + areaWidth - 1]
  void renderFrame(byte *screenBuf,
                   int panelStartCol,
                   int number,
                   const uint8_t *fontData,
                   bool aiWon,
                   bool isNewBest,
                   unsigned long elapsedMs) const {
    clearArea(screenBuf, panelStartCol);

    if (elapsedMs < cfg.flashMs) {
      if (((elapsedMs / 75UL) & 1UL) == 0UL) {
        int flashRow = aiWon ? 0 : (areaHeight - 1);
        for (int x = 0; x < areaWidth; x++) {
          setPixel(screenBuf, panelStartCol, x, flashRow, true);
        }
      }
      return;
    }

    int digits[12];
    int digitCount = extractDigitsMSB(number, digits, 12);
    unsigned long perDigitMs = getPerDigitDurationMs();
    unsigned long animElapsed = elapsedMs - cfg.flashMs;

    int idx = (perDigitMs > 0UL) ? (int)(animElapsed / perDigitMs) : digitCount;
    if (idx < digitCount) {
      int digit = digits[idx];
      unsigned long phaseMs = animElapsed % perDigitMs;
      unsigned long exitMs = getExitDurationMs();

      if (phaseMs < cfg.enterMs) {
        // Phase 1: Vertical join — top half slides down, bottom half slides up
        int offset = 3 - (int)((phaseMs * 3UL) / cfg.enterMs); // 3 -> 2 -> 1
        if (offset < 1) offset = 1;
        drawSplitDigit(screenBuf, panelStartCol, digit, fontData, -offset, offset, 0, 0, false);
      } else if (phaseMs < cfg.enterMs + cfg.holdMs) {
        // Phase 2: Joined full digit hold
        drawSplitDigit(screenBuf, panelStartCol, digit, fontData, 0, 0, 0, 0, false);
      } else if (phaseMs < cfg.enterMs + cfg.holdMs + exitMs) {
        // Phase 3: Horizontal split exit — left half goes left, right half goes right
        unsigned long exitElapsed = phaseMs - (cfg.enterMs + cfg.holdMs);
        int shift = 1 + (int)(exitElapsed / cfg.exitStepMs); // 1 -> 8
        if (shift > 8) shift = 8;
        drawSplitDigit(screenBuf, panelStartCol, digit, fontData, 0, 0, -shift, shift, true);
      }
      // Phase 4 (gap): leave area blank for cfg.digitGapMs
    }

    if ((aiWon || isNewBest) && ((elapsedMs / 300UL) & 1UL) == 0UL) {
      setPixel(screenBuf, panelStartCol, 0, 0, true);
      setPixel(screenBuf, panelStartCol, areaWidth - 1, 0, true);
    }
  }

private:
  int areaWidth;
  int areaHeight;

  void clearArea(byte *screenBuf, int panelStartCol) const {
    for (int x = 0; x < areaWidth; x++) {
      screenBuf[panelStartCol + x] = 0;
    }
  }

  void setPixel(byte *screenBuf, int panelStartCol, int x, int y, bool on) const {
    if (x < 0 || x >= areaWidth || y < 0 || y >= areaHeight) return;
    int idx = panelStartCol + x;
    if (on) screenBuf[idx] |= (byte)(1 << y);
    else    screenBuf[idx] &= (byte)~(1 << y);
  }

  void drawSplitDigit(byte *screenBuf,
                      int panelStartCol,
                      int digit,
                      const uint8_t *fontData,
                      int topShiftY,
                      int botShiftY,
                      int leftShiftX,
                      int rightShiftX,
                      bool isSplitExit) const {
    if (digit < 0 || digit > 9 || fontData == nullptr) return;
    int len = pgm_read_byte(fontData);
    int w = pgm_read_byte(fontData + 1 + digit * len);
    if (w <= 0) return;

    int baseX = (areaWidth - w) / 2;
    int halfRow = areaHeight / 2;
    int halfCol = (w + 1) / 2;

    for (int cx = 0; cx < w; cx++) {
      byte colBits = pgm_read_byte(fontData + 1 + digit * len + 1 + cx);
      for (int ry = 0; ry < areaHeight; ry++) {
        if ((colBits & (1 << ry)) == 0) continue;
        int tx, ty;
        if (!isSplitExit) {
          tx = baseX + cx;
          ty = ry + ((ry < halfRow) ? topShiftY : botShiftY);
        } else {
          tx = baseX + cx + ((cx < halfCol) ? leftShiftX : rightShiftX);
          ty = ry;
        }
        setPixel(screenBuf, panelStartCol, tx, ty, true);
      }
    }
  }
};

#endif // SCORE_DISPLAY_H
