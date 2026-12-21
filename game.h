#ifndef GAME_H
#define GAME_H

#include <Arduino.h>
#include <math.h>

// =======================================================================
// Single-Header Physics-Based Ball Balancing Game (Panels 0..1, 16x8)
//   Panels 0..1 (cols 0..15):  16x8 Ball Balancing Game Arena (EXACTLY 2 panels)
//   Panels 2..7 (cols 16..63): Independent HH:MM:SS Digital Clock (6 panels)
//
// Contains all game modules in one file (matching buckets.h / max7219.h):
//   1. GameState & GameConfig
//   2. BallPhysics (sub-stepped delta-time + predictive AI landing solver)
//   3. PaddleController (3-LED horizontal-only paddle)
//   4. GameInput (hardware-decoupled web + optional physical GPIO buttons)
//   5. GameRenderer (isolated Panels 0..1 renderer via refreshPanelRange)
//   6. GameEngine (state machine + ESP32 Auto-Play AI + manual mode)
// =======================================================================

#define GAME_PANEL_START    0
#define GAME_PANEL_COUNT    2
#define GAME_WIDTH          (GAME_PANEL_COUNT * 8) // 16 columns (x = 0..15)
#define GAME_HEIGHT         8                      // 8 rows     (y = 0..7)
#define GAME_CLOCK_START    2                      // Panel 2 (col 16..63, 48 cols)
#define GAME_CLOCK_END      7                      // Panel 7

// Optional physical push-buttons (disabled by default; zero pin changes)
#ifndef GAME_HW_BUTTONS_ENABLED
#define GAME_HW_BUTTONS_ENABLED 0
#endif

#if GAME_HW_BUTTONS_ENABLED
#define GAME_BTN_LEFT_PIN   1  // Non-strapping ADC1 GPIO on ESP32-C3 SuperMini
#define GAME_BTN_RIGHT_PIN  3  // Non-strapping ADC1 GPIO on ESP32-C3 SuperMini
#define GAME_BTN_START_PIN  5  // Non-strapping ADC1 GPIO on ESP32-C3 SuperMini
#endif

#define GAME_START_DEBOUNCE_MS  180UL
#define GAME_HOLD_WATCHDOG_MS   600UL
#define GAME_HW_DEBOUNCE_MS     40UL

// =======================================================================
// 1. GameState & GameConfig
// =======================================================================
enum GameState : uint8_t {
  CLOCK_MODE   = 0, // Normal 8-panel clock operation (game off)
  GAME_READY   = 1, // Game mode active on Panels 0..1, waiting / counting down
  GAME_PLAYING = 2, // Active ball-balancing physics & scoring
  GAME_OVER    = 3, // Ball missed paddle; showing score animation
  GAME_RESTART = 4  // Short non-blocking wipe animation before relaunch
};

inline const char *gameStateToString(GameState state) {
  switch (state) {
    case CLOCK_MODE:   return "CLOCK_MODE";
    case GAME_READY:   return "GAME_READY";
    case GAME_PLAYING: return "GAME_PLAYING";
    case GAME_OVER:    return "GAME_OVER";
    case GAME_RESTART: return "GAME_RESTART";
    default:           return "CLOCK_MODE";
  }
}

struct GameConfig {
  int   arenaWidth       = GAME_WIDTH;  // 16 LEDs wide (Panels 0 & 1)
  int   arenaHeight      = GAME_HEIGHT; // 8 LEDs tall
  int   paddleWidth      = 3;           // Exactly 3 illuminated LEDs
  int   paddleY          = 7;           // Bottom row of game arena
  float ballRadius       = 0.5f;        // Single LED visual representation

  float gravity          = 10.5f;       // Base downward accel (rows / s^2)
  float initVelX         = 4.2f;        // Initial horizontal velocity (cols / s)
  float initVelY         = -10.8f;      // Initial upward launch velocity (rows / s)
  float minBounceVelY    = 10.4f;       // Smooth lively arc on 8-row matrix
  float maxBounceVelY    = 12.2f;       // Avoid violent ceiling slamming
  float maxVelX          = 8.5f;        // Controllable horizontal speed cap (cols / s)
  float wallDamping      = 0.99f;       // Slight energy loss on wall bounces
  float randomVariation  = 0.40f;       // Small random vx jitter on paddle hit

  float speedScalePerHit = 0.025f;      // Gradual difficulty ramp per successful catch
  float maxSpeedScale    = 1.55f;       // Caps speed so gameplay remains fair
  float paddleMoveSpeed  = 15.0f;       // Smooth, controllable horizontal speed (cols / s)
  bool  autoPlayDefault  = true;        // ESP32 AI plays automatically by default

  unsigned long countdownMs   = 1000UL; // Quick 3-2-1 countdown on start
  unsigned long restartAnimMs = 400UL;  // Wipe transition before relaunch
  unsigned long autoRestartMs = 2000UL; // Score display pause before AI restarts
};

// =======================================================================
// 2. BallPhysics: Sub-stepped Floating-Point 2D Physics + Landing Solver
// =======================================================================
class BallPhysics {
public:
  float ballX = 7.5f;
  float ballY = 5.0f;
  float velocityX = 0.0f;
  float velocityY = 0.0f;
  float gravity = 10.5f;
  float speedScale = 1.0f;

  BallPhysics() {}

  void reset(const GameConfig &cfg, float paddleCenterX) {
    gravity = cfg.gravity;
    speedScale = 1.0f;
    paddleCooldown = 0.0f;
    verticalBounceCount = 0;

    ballX = constrainFloat(paddleCenterX, 1.0f, (float)(cfg.arenaWidth - 2));
    ballY = (float)cfg.paddleY - 1.5f;

    float dir = (random(0, 2) == 0) ? -1.0f : 1.0f;
    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;
    velocityX = dir * cfg.initVelX + jitter;
    velocityY = cfg.initVelY;
  }

  void hoverAbovePaddle(const GameConfig &cfg, float paddleCenterX, unsigned long nowMs) {
    ballX = constrainFloat(paddleCenterX, 0.5f, (float)(cfg.arenaWidth - 1.5f));
    float bob = sinf((float)nowMs * 0.0055f) * 0.45f;
    ballY = (float)cfg.paddleY - 2.3f + bob;
    velocityX = 0.0f;
    velocityY = 0.0f;
  }

  void setGravity(float g) {
    if (g >= 6.0f && g <= 40.0f) {
      gravity = g;
    }
  }

  void update(float deltaTime,
              const GameConfig &cfg,
              float paddleX,
              int score,
              bool &hitPaddle,
              bool &hitWall,
              bool &missedBottom) {
    hitPaddle = false;
    hitWall = false;
    missedBottom = false;

    if (deltaTime <= 0.0f) return;
    if (deltaTime > 0.05f) deltaTime = 0.05f;

    speedScale = 1.0f + (float)score * cfg.speedScalePerHit;
    if (speedScale > cfg.maxSpeedScale) speedScale = cfg.maxSpeedScale;
    const float effectiveGravity = gravity * speedScale * speedScale;

    if (paddleCooldown > 0.0f) {
      paddleCooldown -= deltaTime;
      if (paddleCooldown < 0.0f) paddleCooldown = 0.0f;
    }

    float speedEst = fmaxf(fabsf(velocityX), fabsf(velocityY) + effectiveGravity * deltaTime);
    int steps = (int)ceilf((speedEst * deltaTime) / 0.25f);
    if (steps < 1) steps = 1;
    if (steps > 12) steps = 12;
    const float stepDt = deltaTime / (float)steps;

    const float minX = 0.0f;
    const float maxX = (float)(cfg.arenaWidth - 1);
    const float minY = 0.0f;
    const float paddlePlaneY = (float)cfg.paddleY - 0.5f;

    for (int i = 0; i < steps; i++) {
      const float prevX = ballX;
      const float prevY = ballY;

      velocityY += effectiveGravity * stepDt;
      ballX += velocityX * stepDt;
      ballY += velocityY * stepDt;

      if (ballX < minX) {
        ballX = minX;
        velocityX = fabsf(velocityX) * cfg.wallDamping;
        if (velocityX < 1.2f) velocityX = 1.2f;
        hitWall = true;
      } else if (ballX > maxX) {
        ballX = maxX;
        velocityX = -fabsf(velocityX) * cfg.wallDamping;
        if (velocityX > -1.2f) velocityX = -1.2f;
        hitWall = true;
      }

      if (ballY < minY) {
        ballY = minY;
        velocityY = fabsf(velocityY) * cfg.wallDamping;
        if (velocityY < 1.5f) velocityY = 1.5f;
        hitWall = true;
      }

      if (paddleCooldown <= 0.0f && velocityY > 0.0f &&
          prevY <= paddlePlaneY && ballY >= paddlePlaneY) {
        float denom = ballY - prevY;
        float t = (denom > 0.0001f) ? ((paddlePlaneY - prevY) / denom) : 1.0f;
        t = constrainFloat(t, 0.0f, 1.0f);
        float hitX = prevX + (ballX - prevX) * t;

        float catchLeft  = paddleX - (cfg.ballRadius + 0.15f);
        float catchRight = paddleX + (float)(cfg.paddleWidth - 1) + (cfg.ballRadius + 0.15f);

        if (hitX >= catchLeft && hitX <= catchRight) {
          ballX = constrainFloat(hitX, minX, maxX);
          ballY = paddlePlaneY - 0.02f;
          applyPaddleBounce(cfg, paddleX, hitX);
          paddleCooldown = 0.08f;
          hitPaddle = true;
          break;
        }
      }

      if (ballY > (float)cfg.paddleY + 0.45f) {
        ballY = (float)cfg.paddleY;
        missedBottom = true;
        return;
      }
    }
  }

  int getDrawX(int arenaWidth) const {
    int x = (int)roundf(ballX);
    if (x < 0) return 0;
    if (x >= arenaWidth) return arenaWidth - 1;
    return x;
  }

  int getDrawY(int arenaHeight) const {
    int y = (int)roundf(ballY);
    if (y < 0) return 0;
    if (y >= arenaHeight) return arenaHeight - 1;
    return y;
  }

  // Predict exact X coordinate where the ball will cross the paddle plane (y = 6.5)
  float predictLandingX(const GameConfig &cfg, int score) const {
    float localScale = 1.0f + (float)score * cfg.speedScalePerHit;
    if (localScale > cfg.maxSpeedScale) localScale = cfg.maxSpeedScale;
    const float effG = gravity * localScale * localScale;

    float simX = ballX;
    float simY = ballY;
    float simVx = velocityX;
    float simVy = velocityY;

    const float minX = 0.0f;
    const float maxX = (float)(cfg.arenaWidth - 1);
    const float minY = 0.0f;
    const float paddlePlaneY = (float)cfg.paddleY - 0.5f;
    const float simDt = 0.015f;

    if (simVy > 0.0f && simY >= paddlePlaneY) {
      return constrainFloat(simX, minX, maxX);
    }

    for (int i = 0; i < 240; i++) {
      simVy += effG * simDt;
      simX += simVx * simDt;
      simY += simVy * simDt;

      if (simX < minX) {
        simX = -simX;
        simVx = fabsf(simVx) * cfg.wallDamping;
        if (simVx < 1.2f) simVx = 1.2f;
      } else if (simX > maxX) {
        simX = 2.0f * maxX - simX;
        simVx = -fabsf(simVx) * cfg.wallDamping;
        if (simVx > -1.2f) simVx = -1.2f;
      }

      if (simY < minY) {
        simY = minY;
        simVy = fabsf(simVy) * cfg.wallDamping;
        if (simVy < 1.5f) simVy = 1.5f;
      }

      if (simVy > 0.0f && simY >= paddlePlaneY) {
        return constrainFloat(simX, minX, maxX);
      }
    }

    return constrainFloat(simX, minX, maxX);
  }

private:
  float paddleCooldown = 0.0f;
  int verticalBounceCount = 0;

  static float constrainFloat(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
  }

  void applyPaddleBounce(const GameConfig &cfg, float paddleX, float hitX) {
    float paddleCenter = paddleX + (float)(cfg.paddleWidth - 1) * 0.5f;
    float halfSpan = (float)cfg.paddleWidth * 0.5f;
    float offset = (hitX - paddleCenter) / halfSpan;
    offset = constrainFloat(offset, -1.0f, 1.0f);

    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;

    float targetVx = offset * (cfg.maxVelX * 0.78f * speedScale) + velocityX * 0.22f + jitter;
    float maxScaledVx = cfg.maxVelX * speedScale;
    targetVx = constrainFloat(targetVx, -maxScaledVx, maxScaledVx);

    if (fabsf(targetVx) < 0.85f) {
      verticalBounceCount++;
      if (verticalBounceCount >= 2) {
        targetVx = ((random(0, 2) == 0) ? -1.0f : 1.0f) * (1.8f + fabsf(jitter));
        verticalBounceCount = 0;
      }
    } else {
      verticalBounceCount = 0;
    }

    float edgeFactor = fabsf(offset);
    float baseVy = cfg.maxBounceVelY - edgeFactor * (cfg.maxBounceVelY - cfg.minBounceVelY);
    velocityX = targetVx;
    velocityY = -(baseVy * speedScale);
  }
};

// =======================================================================
// 3. PaddleController: Horizontal-Only 3-LED Paddle
// =======================================================================
class PaddleController {
public:
  float paddleX = 6.0f;
  int   width   = 3;
  int   rowY    = 7;

  PaddleController() {}

  void reset(const GameConfig &cfg) {
    width = cfg.paddleWidth;
    rowY  = cfg.paddleY;
    paddleX = (float)(cfg.arenaWidth - width) * 0.5f;
  }

  void moveBy(float dx, const GameConfig &cfg) {
    width = cfg.paddleWidth;
    rowY  = cfg.paddleY;
    paddleX += dx;
    clamp(cfg);
  }

  void moveLeft(float deltaTime, const GameConfig &cfg) {
    moveBy(-cfg.paddleMoveSpeed * deltaTime, cfg);
  }

  void moveRight(float deltaTime, const GameConfig &cfg) {
    moveBy(cfg.paddleMoveSpeed * deltaTime, cfg);
  }

  void stepLeft(const GameConfig &cfg)  { moveBy(-1.0f, cfg); }
  void stepRight(const GameConfig &cfg) { moveBy(1.0f, cfg); }

  void moveToward(float targetX, float deltaTime, const GameConfig &cfg) {
    float maxLeft = (float)(cfg.arenaWidth - width);
    if (targetX < 0.0f) targetX = 0.0f;
    if (targetX > maxLeft) targetX = maxLeft;

    float diff = targetX - paddleX;
    float maxStep = cfg.paddleMoveSpeed * 2.2f * deltaTime;
    if (fabsf(diff) <= maxStep) {
      paddleX = targetX;
    } else {
      paddleX += (diff > 0.0f ? maxStep : -maxStep);
    }
    clamp(cfg);
  }

  void setTargetNormalized(float norm01, const GameConfig &cfg) {
    if (norm01 < 0.0f) norm01 = 0.0f;
    if (norm01 > 1.0f) norm01 = 1.0f;
    paddleX = norm01 * (float)(cfg.arenaWidth - width);
    clamp(cfg);
  }

  float getCenterX() const {
    return paddleX + (float)(width - 1) * 0.5f;
  }

  int getDrawX(const GameConfig &cfg) const {
    int maxLeft = cfg.arenaWidth - width;
    int x = (int)roundf(paddleX);
    if (x < 0) return 0;
    if (x > maxLeft) return maxLeft;
    return x;
  }

private:
  void clamp(const GameConfig &cfg) {
    float maxLeft = (float)(cfg.arenaWidth - width);
    if (paddleX < 0.0f) paddleX = 0.0f;
    if (paddleX > maxLeft) paddleX = maxLeft;
  }
};

// =======================================================================
// 4. GameInput: Hardware-Decoupled Input Layer
// =======================================================================
class GameInput {
public:
  GameInput() {}

  void begin() {
#if GAME_HW_BUTTONS_ENABLED
    pinMode(GAME_BTN_LEFT_PIN, INPUT_PULLUP);
    pinMode(GAME_BTN_RIGHT_PIN, INPUT_PULLUP);
    pinMode(GAME_BTN_START_PIN, INPUT_PULLUP);
#endif
    reset();
  }

  void reset() {
    webLeftHeld = false;
    webRightHeld = false;
    lastWebHoldMs = 0;
    pendingStepDelta = 0;
    hasTarget = false;
    targetNorm = 0.5f;
    startQueued = false;
    lastStartTriggerMs = 0;
    hwLeftHeld = false;
    hwRightHeld = false;
  }

  void update(unsigned long nowMs) {
    if ((webLeftHeld || webRightHeld) && (nowMs - lastWebHoldMs > GAME_HOLD_WATCHDOG_MS)) {
      webLeftHeld = false;
      webRightHeld = false;
    }
#if GAME_HW_BUTTONS_ENABLED
    pollPhysicalButtons(nowMs);
#endif
  }

  void setHoldLeft(bool active, unsigned long nowMs) {
    webLeftHeld = active;
    if (active) {
      webRightHeld = false;
      hasTarget = false;
      lastWebHoldMs = nowMs;
    }
  }

  void setHoldRight(bool active, unsigned long nowMs) {
    webRightHeld = active;
    if (active) {
      webLeftHeld = false;
      hasTarget = false;
      lastWebHoldMs = nowMs;
    }
  }

  void keepHoldAlive(unsigned long nowMs) {
    if (webLeftHeld || webRightHeld) lastWebHoldMs = nowMs;
  }

  void queueStepLeft()  { hasTarget = false; if (pendingStepDelta > -8) pendingStepDelta--; }
  void queueStepRight() { hasTarget = false; if (pendingStepDelta <  8) pendingStepDelta++; }

  void setTargetNormalized(float norm01) {
    if (norm01 < 0.0f) norm01 = 0.0f;
    if (norm01 > 1.0f) norm01 = 1.0f;
    targetNorm = norm01;
    hasTarget = true;
    webLeftHeld = false;
    webRightHeld = false;
  }

  void triggerStart(unsigned long nowMs) {
    if (nowMs - lastStartTriggerMs >= GAME_START_DEBOUNCE_MS) {
      startQueued = true;
      lastStartTriggerMs = nowMs;
    }
  }

  bool isLeftHeld() const  { return webLeftHeld || hwLeftHeld; }
  bool isRightHeld() const { return webRightHeld || hwRightHeld; }

  int consumeStepDelta() {
    int d = pendingStepDelta;
    pendingStepDelta = 0;
    return d;
  }

  bool hasActiveTarget() const    { return hasTarget; }
  float getTargetNormalized() const { return targetNorm; }
  void clearTarget()              { hasTarget = false; }

  bool consumeStartPressed() {
    if (!startQueued) return false;
    startQueued = false;
    return true;
  }

private:
  bool webLeftHeld = false;
  bool webRightHeld = false;
  unsigned long lastWebHoldMs = 0;

  int pendingStepDelta = 0;
  bool hasTarget = false;
  float targetNorm = 0.5f;

  bool startQueued = false;
  unsigned long lastStartTriggerMs = 0;

  bool hwLeftHeld = false;
  bool hwRightHeld = false;

#if GAME_HW_BUTTONS_ENABLED
  bool lastRawStart = HIGH;
  bool stableStart = HIGH;
  unsigned long startEdgeMs = 0;

  void pollPhysicalButtons(unsigned long nowMs) {
    hwLeftHeld  = (digitalRead(GAME_BTN_LEFT_PIN) == LOW);
    hwRightHeld = (digitalRead(GAME_BTN_RIGHT_PIN) == LOW);

    bool rawStart = digitalRead(GAME_BTN_START_PIN);
    if (rawStart != lastRawStart) {
      lastRawStart = rawStart;
      startEdgeMs = nowMs;
    }
    if ((nowMs - startEdgeMs) >= GAME_HW_DEBOUNCE_MS && rawStart != stableStart) {
      stableStart = rawStart;
      if (stableStart == LOW) triggerStart(nowMs);
    }
  }
#endif
};

// =======================================================================
// 5. GameRenderer: Isolated 16x8 Renderer for Panels 0..1 (cols 0..15)
//    NEVER modifies scr[16..63] (clock Panels 2..7)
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

  void drawTinyDigit(byte *screenBuf, int digit, int col, const uint8_t *fontData) const {
    if (digit < 0 || digit > 9) return;
    int len = pgm_read_byte(fontData);
    int w = pgm_read_byte(fontData + 1 + digit * len);
    for (int i = 0; i < w; i++) {
      int x = col + i;
      if (x >= 0 && x < GAME_WIDTH) {
        screenBuf[GAME_PANEL_START * 8 + x] = pgm_read_byte(fontData + 1 + digit * len + 1 + i);
      }
    }
  }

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
      setPixel(screenBuf, ballX, ballY, true);
      if (((millis() / 450UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    } else {
      unsigned long stepMs = countdownTotalMs / 3UL;
      if (stepMs < 1UL) stepMs = 1UL;
      int num = 3 - (int)(countdownElapsedMs / stepMs);
      if (num < 1) num = 1;
      if (num > 3) num = 3;

      unsigned long inStep = countdownElapsedMs % stepMs;
      if (inStep < stepMs - 80UL) {
        drawCenteredNumber(screenBuf, num, digitFont);
      }
      clearRow(screenBuf, paddleY);
      drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    }

    flushGamePanels();
  }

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

    if (hitAnimAgeMs < 100UL) {
      setPixel(screenBuf, 0, paddleY, true);
      setPixel(screenBuf, GAME_WIDTH - 1, paddleY, true);
      if (milestoneBurst) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    setPixel(screenBuf, ballX, ballY, true);

    flushGamePanels();
  }

  void renderGameOver(byte *screenBuf,
                      int score,
                      int bestScore,
                      unsigned long elapsedMs,
                      const uint8_t *digitFont) const {
    clearArea(screenBuf);

    if (elapsedMs < 450UL) {
      if (((elapsedMs / 110UL) & 1UL) == 0UL) {
        for (int x = 0; x < GAME_WIDTH; x++) {
          setPixel(screenBuf, x, GAME_HEIGHT - 1, true);
        }
      }
    } else if (elapsedMs < 1100UL) {
      int filled = score;
      if (filled > GAME_WIDTH) filled = GAME_WIDTH;
      int progress = (int)(((elapsedMs - 450UL) * (unsigned long)(filled + 1)) / 550UL);
      if (progress > filled) progress = filled;
      for (int x = 0; x < progress; x++) {
        setPixel(screenBuf, x, GAME_HEIGHT - 1, true);
      }
    } else {
      drawCenteredNumber(screenBuf, score, digitFont);
      if (score > 0 && score >= bestScore && ((elapsedMs / 350UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    flushGamePanels();
  }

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

// =======================================================================
// 6. GameEngine: Main Controller (Auto-Play ESP32 AI + Manual Mode)
// =======================================================================
class GameEngine {
public:
  GameConfig       config;
  BallPhysics      physics;
  PaddleController paddle;
  GameInput        input;
  GameRenderer     renderer;

  GameEngine() {}

  void begin(int savedHighScore = 0) {
    input.begin();
    paddle.reset(config);
    physics.reset(config, paddle.getCenterX());
    highScore = (savedHighScore >= 0 && savedHighScore <= 9999) ? savedHighScore : 0;
    state = CLOCK_MODE;
    autoPlay = config.autoPlayDefault;
    aiAimOffset = 0.0f;
    aiTargetX = paddle.paddleX;
    score = 0;
    lastScore = 0;
    countdownActive = false;
    highScoreDirty = false;
    lastUpdateMs = millis();
  }

  GameState getState() const { return state; }
  bool isEnabled() const     { return state != CLOCK_MODE; }
  bool isAutoPlay() const    { return autoPlay; }
  int getScore() const       { return score; }
  int getHighScore() const   { return highScore; }
  float getSpeedScale() const { return physics.speedScale; }

  void setAutoPlay(bool enable) {
    autoPlay = enable;
    input.reset();
    if (autoPlay) {
      pickNextAiAimOffset();
      if (state == GAME_READY && !countdownActive) {
        beginCountdown(millis());
      }
    }
  }

  bool consumeHighScoreDirty() {
    if (!highScoreDirty) return false;
    highScoreDirty = false;
    return true;
  }

  void setGameMode(bool enable, byte *screenBuf) {
    if (enable) {
      if (state == CLOCK_MODE) {
        input.reset();
        paddle.reset(config);
        physics.reset(config, paddle.getCenterX());
        score = 0;
        countdownActive = false;
        state = GAME_READY;
        stateEnterMs = millis();
        lastUpdateMs = stateEnterMs;
        lastRenderMs = 0;
        lastHitAnimMs = 0;
        lastWallAnimMs = 0;
        pickNextAiAimOffset();
        if (autoPlay) {
          beginCountdown(stateEnterMs);
        }
        renderer.renderReady(screenBuf, countdownActive, 0, config.countdownMs,
                             physics.getDrawX(config.arenaWidth),
                             physics.getDrawY(config.arenaHeight),
                             paddle.getDrawX(config), paddle.rowY, paddle.width,
                             dig3x8);
      }
    } else {
      state = CLOCK_MODE;
      countdownActive = false;
      input.reset();
    }
  }

  void startOrRestart() {
    if (state == CLOCK_MODE) return;
    input.triggerStart(millis());
  }

  void tick(byte *screenBuf) {
    if (state == CLOCK_MODE) return;

    unsigned long nowMs = millis();
    input.update(nowMs);

    float dt = (float)(nowMs - lastUpdateMs) / 1000.0f;
    lastUpdateMs = nowMs;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.05f) dt = 0.05f;

    if (input.consumeStartPressed()) {
      if (state == GAME_READY && !countdownActive) {
        beginCountdown(nowMs);
      } else if (state == GAME_OVER || state == GAME_PLAYING || (state == GAME_READY && countdownActive)) {
        state = GAME_RESTART;
        stateEnterMs = nowMs;
        countdownActive = false;
      }
    }

    if (state == GAME_PLAYING) {
      if (autoPlay) updatePaddleAI(dt);
      else          updatePaddleFromInput(dt);
    } else if (state == GAME_READY && !autoPlay) {
      updatePaddleFromInput(dt);
    }

    switch (state) {
      case GAME_READY:
        physics.hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
        if (countdownActive && (nowMs - stateEnterMs >= config.countdownMs)) {
          state = GAME_PLAYING;
          stateEnterMs = nowMs;
          score = 0;
          countdownActive = false;
          physics.reset(config, paddle.getCenterX());
        }
        break;

      case GAME_PLAYING: {
        bool hitPaddle = false;
        bool hitWall = false;
        bool missedBottom = false;

        physics.update(dt, config, paddle.paddleX, score, hitPaddle, hitWall, missedBottom);

        if (hitPaddle) {
          score++;
          lastScore = score;
          lastHitAnimMs = nowMs;
          pickNextAiAimOffset();
          if (score > highScore) {
            highScore = score;
            highScoreDirty = true;
          }
        }
        if (hitWall) lastWallAnimMs = nowMs;
        if (missedBottom) {
          lastScore = score;
          state = GAME_OVER;
          stateEnterMs = nowMs;
        }
        break;
      }

      case GAME_OVER:
        if (autoPlay && (nowMs - stateEnterMs >= config.autoRestartMs)) {
          state = GAME_RESTART;
          stateEnterMs = nowMs;
        }
        break;

      case GAME_RESTART:
        if (nowMs - stateEnterMs >= config.restartAnimMs) {
          paddle.reset(config);
          score = 0;
          state = GAME_READY;
          beginCountdown(nowMs);
        }
        break;

      default:
        break;
    }

    if (nowMs - lastRenderMs >= 16UL) {
      lastRenderMs = nowMs;
      renderCurrentState(screenBuf, nowMs);
    }
  }

  void applyTuning(float newGravity, float newBaseSpeed) {
    if (newGravity >= 6.0f && newGravity <= 40.0f) {
      config.gravity = newGravity;
      physics.setGravity(newGravity);
    }
    if (newBaseSpeed >= 2.0f && newBaseSpeed <= 12.0f) {
      config.initVelX = newBaseSpeed;
      config.maxVelX = newBaseSpeed * 2.15f;
    }
  }

  void resetTuningDefaults() {
    GameConfig defaults;
    config.gravity = defaults.gravity;
    config.initVelX = defaults.initVelX;
    config.maxVelX = defaults.maxVelX;
    physics.setGravity(defaults.gravity);
  }

  String getStatusJson(bool bucketsEnabled) const {
    float normPaddle = paddle.paddleX / (float)(config.arenaWidth - config.paddleWidth);
    if (normPaddle < 0.0f) normPaddle = 0.0f;
    if (normPaddle > 1.0f) normPaddle = 1.0f;

    String json;
    json.reserve(256);
    json += "{";
    json += "\"enabled\":" + String(isEnabled() ? "true" : "false") + ",";
    json += "\"autoPlay\":" + String(autoPlay ? "true" : "false") + ",";
    json += "\"buckets\":" + String(bucketsEnabled ? "true" : "false") + ",";
    json += "\"state\":\"" + String(gameStateToString(state)) + "\",";
    json += "\"countdown\":" + String(countdownActive ? "true" : "false") + ",";
    json += "\"score\":" + String(score) + ",";
    json += "\"best\":" + String(highScore) + ",";
    json += "\"speed\":" + String(physics.speedScale, 2) + ",";
    json += "\"gravity\":" + String(config.gravity, 1) + ",";
    json += "\"baseSpeed\":" + String(config.initVelX, 1) + ",";
    json += "\"paddle\":" + String((int)roundf(normPaddle * 100.0f)) + ",";
    json += "\"ballX\":" + String(physics.ballX, 2) + ",";
    json += "\"ballY\":" + String(physics.ballY, 2);
    json += "}";
    return json;
  }

private:
  GameState state = CLOCK_MODE;
  bool autoPlay = true;
  float aiAimOffset = 0.0f;
  float aiTargetX = 6.5f;
  bool countdownActive = false;
  int score = 0;
  int lastScore = 0;
  int highScore = 0;
  bool highScoreDirty = false;

  unsigned long stateEnterMs = 0;
  unsigned long lastUpdateMs = 0;
  unsigned long lastRenderMs = 0;
  unsigned long lastHitAnimMs = 0;
  unsigned long lastWallAnimMs = 0;

  void pickNextAiAimOffset() {
    aiAimOffset = ((float)random(-70, 71) / 100.0f);
  }

  void updatePaddleAI(float dt) {
    float predictedX = physics.predictLandingX(config, score);
    float desiredOffset = aiAimOffset;

    if (predictedX < 1.2f && desiredOffset < 0.0f) desiredOffset = 0.0f;
    if (predictedX > (float)(config.arenaWidth - 2) && desiredOffset > 0.0f) desiredOffset = 0.0f;

    float centerTarget = predictedX - desiredOffset;
    aiTargetX = centerTarget - (float)(config.paddleWidth - 1) * 0.5f;

    float maxLeft = (float)(config.arenaWidth - config.paddleWidth);
    if (aiTargetX < 0.0f) aiTargetX = 0.0f;
    if (aiTargetX > maxLeft) aiTargetX = maxLeft;

    float trackScale = (physics.velocityY > 0.0f) ? 1.15f : 0.48f;
    float scaledSpeedScale = (physics.speedScale < 1.0f) ? 1.0f : physics.speedScale;
    paddle.moveToward(aiTargetX, dt * trackScale * scaledSpeedScale, config);
  }

  void beginCountdown(unsigned long nowMs) {
    countdownActive = true;
    stateEnterMs = nowMs;
    score = 0;
    physics.hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
  }

  void updatePaddleFromInput(float dt) {
    int stepDelta = input.consumeStepDelta();
    if (stepDelta != 0) paddle.moveBy((float)stepDelta, config);

    if (input.hasActiveTarget()) {
      float targetX = input.getTargetNormalized() * (float)(config.arenaWidth - config.paddleWidth);
      paddle.moveToward(targetX, dt, config);
      if (fabsf(targetX - paddle.paddleX) < 0.05f) input.clearTarget();
    } else if (input.isLeftHeld()) {
      paddle.moveLeft(dt, config);
    } else if (input.isRightHeld()) {
      paddle.moveRight(dt, config);
    }
  }

  void renderCurrentState(byte *screenBuf, unsigned long nowMs) {
    switch (state) {
      case GAME_READY:
        renderer.renderReady(screenBuf, countdownActive, nowMs - stateEnterMs, config.countdownMs,
                             physics.getDrawX(config.arenaWidth),
                             physics.getDrawY(config.arenaHeight),
                             paddle.getDrawX(config), paddle.rowY, paddle.width, dig3x8);
        break;

      case GAME_PLAYING: {
        unsigned long hitAge  = (lastHitAnimMs > 0) ? (nowMs - lastHitAnimMs) : 9999UL;
        unsigned long wallAge = (lastWallAnimMs > 0) ? (nowMs - lastWallAnimMs) : 9999UL;
        bool milestone = (score > 0 && (score % 5) == 0);
        renderer.renderPlaying(screenBuf,
                               physics.getDrawX(config.arenaWidth),
                               physics.getDrawY(config.arenaHeight),
                               paddle.getDrawX(config), paddle.rowY, paddle.width,
                               hitAge, wallAge, score, milestone);
        break;
      }

      case GAME_OVER:
        renderer.renderGameOver(screenBuf, lastScore, highScore, nowMs - stateEnterMs, dig3x8);
        break;

      case GAME_RESTART:
        renderer.renderRestart(screenBuf, nowMs - stateEnterMs, config.restartAnimMs);
        break;

      default:
        break;
    }
  }
};

#endif // GAME_H
