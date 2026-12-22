#ifndef GAME_H
#define GAME_H

#include <Arduino.h>
#include <math.h>
#include <string.h>
#if defined(ESP32)
#include <Preferences.h>
#endif

// =======================================================================
// Single-Header Physics-Based Ball Balancing Game (Panels 0..1, 16x8)
//   Panels 0..1 (cols 0..15):  16x8 Ball Balancing Game Arena (EXACTLY 2 panels)
//   Panels 2..7 (cols 16..63): Independent HH:MM:SS Digital Clock (6 panels)
//
// Features:
//   1. GameState, GameConfig & AI Mode (RL AI / Smart AI / Manual)
//   2. BallPhysics (sub-stepped delta-time + predictive landing solver)
//   3. Multi-Ball support (1 -> 2 -> 3 balls as AI masters each stage)
//   4. PaddleController (3-LED horizontal-only paddle)
//   5. GameInput (hardware-decoupled web + optional physical GPIO buttons)
//   6. QLearningAgent (on-device tabular Q-Learning Reinforcement Learning)
//   7. GameRenderer (isolated Panels 0..1 renderer via refreshPanelRange)
//   8. GameEngine (state machine + Auto-Difficulty Curriculum decided by AI wins)
// =======================================================================

#define GAME_PANEL_START    0
#define GAME_PANEL_COUNT    2
#define GAME_WIDTH          (GAME_PANEL_COUNT * 8) // 16 columns (x = 0..15)
#define GAME_HEIGHT         8                      // 8 rows     (y = 0..7)
#define GAME_CLOCK_START    2                      // Panel 2 (col 16..63, 48 cols)
#define GAME_CLOCK_END      7                      // Panel 7
#define GAME_MAX_BALLS      16                     // Hardware-safe pool (full 16-col width; no artificial 3-ball cap)
#define RL_WINDOW_SIZE      20                     // Rolling mastery window so AI stays & improves win rate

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
#define RL_DECISION_INTERVAL_MS 40UL  // Crisp real-time multi-ball reflexes (no sluggish blind gaps)

// Compact RL state-space dimensions (~1.9 KB RAM total)
#define RL_DX_BINS      9   // Relative paddle->ball X offset (-4..+4)
#define RL_VY_BINS      2   // Rising (0) vs Falling (1)
#define RL_Y_BINS       3   // High (0), Mid (1), Low/Danger (2)
#define RL_VX_BINS      3   // Moving Left (0), Nearly Straight (1), Right (2)
#define RL_NUM_STATES   (RL_DX_BINS * RL_VY_BINS * RL_Y_BINS * RL_VX_BINS) // 162
#define RL_NUM_ACTIONS  3   // 0 = LEFT, 1 = STAY, 2 = RIGHT
#define RL_TOTAL_Q      (RL_NUM_STATES * RL_NUM_ACTIONS) // 486 floats (~1.9 KB)

#define RL_SAVE_NAMESPACE   "rlgame"
#define RL_SAVE_KEY         "state"
#define RL_SAVE_MAGIC       0x524C4731UL // "RLG1"
#define RL_SAVE_VERSION     2
#define RL_SAVE_INTERVAL_MS 20000UL      // Min flash write interval during live play

// Checksummed snapshot persisted in ESP32 NVS flash across power cuts
struct RLSaveData {
  uint32_t magic;
  uint16_t version;
  uint16_t qCount;

  uint8_t  gameModeOn;      // 1 = automatically resume Game Mode on boot
  uint8_t  aiMode;          // 0=manual, 1=smart, 2=rl
  uint8_t  activeBalls;     // 1..GAME_MAX_BALLS
  uint8_t  consecutiveWins;
  int32_t  level;
  int32_t  targetCatches;
  int32_t  highScore;
  float    levelSpeed;

  // Full autonomous AI parameters
  uint8_t  paddleWidth;     // 2..4 LEDs
  uint8_t  reserved[3];
  float    gravity;
  float    paddleMoveSpeed;
  float    alpha;

  int32_t  episodes;
  int32_t  wins;
  int32_t  totalCatches;
  float    epsilon;
  float    avgReward;
  float    lastEpReward;

  float    qTable[RL_TOTAL_Q];
  uint32_t checksum;
};

inline uint32_t rlComputeChecksum(const uint8_t *data, size_t len) {
  uint32_t h = 2166136261UL; // FNV-1a 32-bit
  for (size_t i = 0; i < len; i++) {
    h ^= (uint32_t)data[i];
    h *= 16777619UL;
  }
  return h;
}

// =======================================================================
// 1. GameState, AIMode & GameConfig
// =======================================================================
enum GameState : uint8_t {
  CLOCK_MODE   = 0,
  GAME_READY   = 1,
  GAME_PLAYING = 2,
  GAME_OVER    = 3,
  GAME_RESTART = 4
};

enum GameAIMode : uint8_t {
  AI_MANUAL = 0, // Player controls paddle via web UI / keyboard / buttons
  AI_SMART  = 1, // Predictive physics AI (always efficient showcase)
  AI_RL     = 2  // On-device Tabular Q-Learning RL AI + Auto-Curriculum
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

inline const char *gameAIModeToString(GameAIMode mode) {
  switch (mode) {
    case AI_MANUAL: return "manual";
    case AI_SMART:  return "smart";
    case AI_RL:     return "rl";
    default:        return "rl";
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

  float speedScalePerHit = 0.015f;      // Gentle in-round ramp (main ramp = AI decisions!)
  float maxSpeedScale    = 20.0f;       // Float-safety bound only (no gameplay limit)
  float minSpeedScale    = 0.25f;       // Float-safety floor only (no gameplay limit)
  float paddleMoveSpeed  = 13.0f;       // Initial tray speed (AI adjusts freely!)
  bool  autoPlayDefault  = true;        // ESP32 AI plays automatically by default
  GameAIMode defaultAIMode = AI_RL;     // Start in live RL training mode!

  unsigned long countdownMs   = 900UL;  // Quick 3-2-1 countdown on start
  unsigned long restartAnimMs = 360UL;  // Wipe transition before relaunch
  unsigned long autoRestartMs = 1300UL; // Brief score display before next RL episode
};

// =======================================================================
// 2. BallPhysics: Sub-stepped Floating-Point 2D Physics + Landing Solver
// =======================================================================
class BallPhysics {
public:
  bool  active    = false;
  float ballX     = 7.5f;
  float ballY     = 5.0f;
  float velocityX = 0.0f;
  float velocityY = 0.0f;
  float gravity   = 10.5f;
  float speedScale = 1.0f;

  BallPhysics() {}

  void reset(const GameConfig &cfg, float startX, float startY, float speedMult = 1.0f, float dirSign = 0.0f) {
    active = true;
    gravity = cfg.gravity;
    speedScale = (speedMult < 0.7f) ? 0.7f : ((speedMult > cfg.maxSpeedScale) ? cfg.maxSpeedScale : speedMult);
    paddleCooldown = 0.0f;
    verticalBounceCount = 0;

    ballX = constrainFloat(startX, 1.0f, (float)(cfg.arenaWidth - 2));
    ballY = constrainFloat(startY, 0.5f, (float)cfg.paddleY - 1.2f);

    float dir = (dirSign != 0.0f) ? (dirSign > 0.0f ? 1.0f : -1.0f)
                                  : ((random(0, 2) == 0) ? -1.0f : 1.0f);
    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;
    velocityX = (dir * cfg.initVelX + jitter) * speedScale;
    velocityY = cfg.initVelY * speedScale;
  }

  void hoverAbovePaddle(const GameConfig &cfg, float paddleCenterX, unsigned long nowMs) {
    active = true;
    ballX = constrainFloat(paddleCenterX, 0.5f, (float)(cfg.arenaWidth - 1.5f));
    float bob = sinf((float)nowMs * 0.0055f) * 0.45f;
    ballY = (float)cfg.paddleY - 2.3f + bob;
    velocityX = 0.0f;
    velocityY = 0.0f;
  }

  void setGravity(float g) {
    if (isfinite(g) && g >= 2.0f && g <= 60.0f) gravity = g;
  }

  void update(float deltaTime,
              const GameConfig &cfg,
              float paddleX,
              float levelSpeedMult,
              int score,
              bool &hitPaddle,
              bool &hitWall,
              bool &missedBottom) {
    hitPaddle = false;
    hitWall = false;
    missedBottom = false;

    if (!active || deltaTime <= 0.0f) return;
    if (deltaTime > 0.05f) deltaTime = 0.05f;

    speedScale = levelSpeedMult + (float)score * cfg.speedScalePerHit;
    if (speedScale > cfg.maxSpeedScale) speedScale = cfg.maxSpeedScale;
    const float effectiveGravity = gravity * speedScale * speedScale;

    if (paddleCooldown > 0.0f) {
      paddleCooldown -= deltaTime;
      if (paddleCooldown < 0.0f) paddleCooldown = 0.0f;
    }

    float speedEst = fmaxf(fabsf(velocityX), fabsf(velocityY) + effectiveGravity * deltaTime);
    int steps = (int)ceilf((speedEst * deltaTime) / 0.25f);
    if (steps < 1) steps = 1;
    if (steps > 24) steps = 24;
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

  // Ceiling-reflection-aware time (seconds) until ball crosses paddle plane
  float estimateTimeToPaddle(const GameConfig &cfg, float levelSpeedMult, int score) const {
    if (!active) return 999.0f;
    float localScale = levelSpeedMult + (float)score * cfg.speedScalePerHit;
    if (localScale > cfg.maxSpeedScale) localScale = cfg.maxSpeedScale;
    float effG = gravity * localScale * localScale;
    float planeY = (float)cfg.paddleY - 0.5f;
    float dist = planeY - ballY;
    if (dist <= 0.0f) return 0.0f;

    // If rising fast enough to bounce off ceiling (y = 0), compute exact reflected time
    if (velocityY < 0.0f) {
      float tTop = (-velocityY) / effG;
      float apexY = ballY + velocityY * tTop + 0.5f * effG * tTop * tTop;
      if (apexY < 0.0f) {
        float discTop = velocityY * velocityY - 2.0f * effG * ballY;
        if (discTop >= 0.0f) {
          float tHit = (-velocityY - sqrtf(discTop)) / effG;
          float vyAfter = fabsf(velocityY + effG * tHit) * cfg.wallDamping;
          if (vyAfter < 1.5f) vyAfter = 1.5f;
          float discDown = vyAfter * vyAfter + 2.0f * effG * planeY;
          float tDown = (-vyAfter + sqrtf(discDown)) / effG;
          return tHit + tDown;
        }
      }
    }

    float disc = velocityY * velocityY + 2.0f * effG * dist;
    if (disc < 0.0f) return 99.0f;
    float t = (-velocityY + sqrtf(disc)) / effG;
    return (t > 0.0f) ? t : 0.0f;
  }

  // Predict exact X coordinate where ball crosses paddle plane (for Smart AI)
  float predictLandingX(const GameConfig &cfg, float levelSpeedMult, int score) const {
    float localScale = levelSpeedMult + (float)score * cfg.speedScalePerHit;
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
    float offset = constrainFloat((hitX - paddleCenter) / halfSpan, -1.0f, 1.0f);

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

  void moveLeft(float deltaTime, const GameConfig &cfg, float speedMult = 1.0f) {
    moveBy(-cfg.paddleMoveSpeed * speedMult * deltaTime, cfg);
  }

  void moveRight(float deltaTime, const GameConfig &cfg, float speedMult = 1.0f) {
    moveBy(cfg.paddleMoveSpeed * speedMult * deltaTime, cfg);
  }

  void stepLeft(const GameConfig &cfg)  { moveBy(-1.0f, cfg); }
  void stepRight(const GameConfig &cfg) { moveBy(1.0f, cfg); }

  void moveToward(float targetX, float deltaTime, const GameConfig &cfg, float speedMult = 1.0f) {
    float maxLeft = (float)(cfg.arenaWidth - width);
    if (targetX < 0.0f) targetX = 0.0f;
    if (targetX > maxLeft) targetX = maxLeft;

    float diff = targetX - paddleX;
    float maxStep = cfg.paddleMoveSpeed * 2.1f * speedMult * deltaTime;
    if (fabsf(diff) <= maxStep) paddleX = targetX;
    else paddleX += (diff > 0.0f ? maxStep : -maxStep);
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

  bool hasActiveTarget() const      { return hasTarget; }
  float getTargetNormalized() const { return targetNorm; }
  void clearTarget()                { hasTarget = false; }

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
// 5. QLearningAgent: Real On-Device Tabular Q-Learning (ESP32-C3 Friendly)
//    - 162 states x 3 actions = 486 floats (~1.9 KB RAM)
//    - Bellman update: Q(s,a) += alpha * (r + gamma * max(Q(s',*)) - Q(s,a))
//    - Epsilon-greedy exploration that re-opens when difficulty increases!
// =======================================================================
class QLearningAgent {
public:
  float alpha       = 0.10f; // Slow, steady learning rate (retains past mastery!)
  float gamma       = 0.94f; // Longer horizon for optimal multi-ball decisions
  float epsilon     = 0.90f; // Broad early exploration
  float minEpsilon  = 0.012f; // Low lifelong floor (keeps refining without random drops!)
  float decayFactor = 0.985f; // Gradual decay so learning stays visible & lifelong

  int   episodes     = 0;
  int   wins         = 0;
  int   totalCatches = 0;
  float lastEpReward = 0.0f;
  float avgReward    = 0.0f;

  // Pending transition between decision steps
  bool  hasPrev      = false;
  int   prevState    = 0;
  int   prevAction   = 1;
  float prevAbsDx    = 0.0f;
  float epRewardAcc  = 0.0f;

  QLearningAgent() { resetBrain(); }

  void resetBrain() {
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        qTable[s][a] = 0.0f;
      }
    }
    epsilon = 0.90f;
    episodes = 0;
    wins = 0;
    totalCatches = 0;
    lastEpReward = 0.0f;
    avgReward = 0.0f;
    resetEpisode();
  }

  void resetEpisode() {
    hasPrev = false;
    prevState = 0;
    prevAction = 1;
    prevAbsDx = 0.0f;
    epRewardAcc = 0.0f;
  }

  // Maturity-aware exploration boost: stops sabotaging a trained brain with random noise
  void boostExploration(float floorEps) {
    int knowPct = getKnowledgePercent();
    float scale = 1.0f;
    if (knowPct >= 85)      scale = 0.22f; // Mature brain: gentle fine-tuning only
    else if (knowPct >= 65) scale = 0.50f; // Learning brain: moderate re-exploration
    float scaledFloor = floorEps * scale;
    if (scaledFloor < minEpsilon) scaledFloor = minEpsilon;
    if (epsilon < scaledFloor) {
      epsilon = scaledFloor;
    }
    // Also settle alpha gently as brain matures so mastered skills aren't overwritten
    if (knowPct >= 85 && alpha > 0.06f) {
      alpha = fmaxf(0.04f, alpha * 0.92f);
    }
  }

  // Quantize urgent ball state relative to paddle center into [0..161]
  int encodeState(float paddleCenterX, float ballX, float ballY, float vx, float vy) const {
    float dx = ballX - paddleCenterX;
    int dxBin;
    if (dx <= -6.0f)      dxBin = 0;
    else if (dx <= -3.5f) dxBin = 1;
    else if (dx <= -1.8f) dxBin = 2;
    else if (dx <= -0.6f) dxBin = 3;
    else if (dx <   0.6f) dxBin = 4;
    else if (dx <   1.8f) dxBin = 5;
    else if (dx <   3.5f) dxBin = 6;
    else if (dx <   6.0f) dxBin = 7;
    else                  dxBin = 8;

    int vyBin = (vy >= 0.0f) ? 1 : 0;

    int yBin;
    if (ballY < 2.5f)      yBin = 0;
    else if (ballY < 5.0f) yBin = 1;
    else                   yBin = 2;

    int vxBin;
    if (vx < -1.5f)     vxBin = 0;
    else if (vx > 1.5f) vxBin = 2;
    else                vxBin = 1;

    return (((dxBin * RL_VY_BINS + vyBin) * RL_Y_BINS + yBin) * RL_VX_BINS) + vxBin;
  }

  // Epsilon-greedy action selection with optional center deadband to stop tray jitter
  int chooseAction(int state, float relDx = 99.0f) const {
    if (state < 0) state = 0;
    if (state >= RL_NUM_STATES) state = RL_NUM_STATES - 1;

    float r = (float)random(0, 1000) / 1000.0f;
    if (r < epsilon) {
      return (int)random(0, RL_NUM_ACTIONS);
    }

    if (qTable[state][0] == qTable[state][1] && qTable[state][1] == qTable[state][2]) {
      return (int)random(0, RL_NUM_ACTIONS);
    }

    int bestAction = 1;
    float bestQ = qTable[state][1];
    if (qTable[state][0] > bestQ) { bestQ = qTable[state][0]; bestAction = 0; }
    if (qTable[state][2] > bestQ) { bestQ = qTable[state][2]; bestAction = 2; }

    // Optimal calm hold when tray is already aligned directly under target ball
    if (fabsf(relDx) <= 0.35f && qTable[state][1] >= bestQ - 0.25f) {
      return 1;
    }
    return bestAction;
  }

  void learn(int state, int action, float reward, int nextState, bool terminal) {
    if (state < 0 || state >= RL_NUM_STATES || action < 0 || action >= RL_NUM_ACTIONS) return;

    float maxNextQ = 0.0f;
    if (!terminal && nextState >= 0 && nextState < RL_NUM_STATES) {
      maxNextQ = qTable[nextState][0];
      if (qTable[nextState][1] > maxNextQ) maxNextQ = qTable[nextState][1];
      if (qTable[nextState][2] > maxNextQ) maxNextQ = qTable[nextState][2];
    }

    float target = reward + (terminal ? 0.0f : (gamma * maxNextQ));
    qTable[state][action] += alpha * (target - qTable[state][action]);
    epRewardAcc += reward;
  }

  void finishEpisode(bool won) {
    episodes++;
    if (won) wins++;
    lastEpReward = epRewardAcc;
    if (episodes == 1) avgReward = lastEpReward;
    else avgReward = avgReward * 0.85f + lastEpReward * 0.15f;

    epsilon *= decayFactor;
    if (epsilon < minEpsilon) epsilon = minEpsilon;
    resetEpisode();
  }

  // Approximate % of Q-table entries updated (nice progress metric for UI)
  int getKnowledgePercent() const {
    int learned = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        if (fabsf(qTable[s][a]) > 0.05f) learned++;
      }
    }
    return (learned * 100) / (RL_NUM_STATES * RL_NUM_ACTIONS);
  }

  void exportQTable(float *outBuf) const {
    int idx = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        outBuf[idx++] = qTable[s][a];
      }
    }
  }

  void importQTable(const float *inBuf) {
    int idx = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        float v = inBuf[idx++];
        if (!isfinite(v) || v > 500.0f || v < -500.0f) v = 0.0f;
        qTable[s][a] = v;
      }
    }
  }

private:
  float qTable[RL_NUM_STATES][RL_NUM_ACTIONS];
};

// =======================================================================
// 6. GameRenderer: Isolated 16x8 Renderer for Panels 0..1 (cols 0..15)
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
      if (inStep < stepMs - 70UL) {
        drawCenteredNumber(screenBuf, num, digitFont);
      }
      clearRow(screenBuf, paddleY);
      drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    }

    flushGamePanels();
  }

  void renderPlayingMulti(byte *screenBuf,
                          const BallPhysics *balls,
                          int ballCount,
                          int arenaWidth,
                          int arenaHeight,
                          int paddleDrawX, int paddleY, int paddleWidth,
                          unsigned long hitAnimAgeMs,
                          unsigned long levelUpAnimAgeMs,
                          bool milestoneBurst) const {
    clearArea(screenBuf);

    // Subtle celebration sweep across top row when AI beats a stage & levels up!
    if (levelUpAnimAgeMs < 520UL) {
      int span = (int)((levelUpAnimAgeMs * (GAME_WIDTH / 2 + 1)) / 420UL);
      for (int i = 0; i < span && i < GAME_WIDTH / 2; i++) {
        setPixel(screenBuf, (GAME_WIDTH / 2) - 1 - i, 0, true);
        setPixel(screenBuf, (GAME_WIDTH / 2) + i, 0, true);
      }
    } else if (hitAnimAgeMs < 100UL) {
      setPixel(screenBuf, 0, paddleY, true);
      setPixel(screenBuf, GAME_WIDTH - 1, paddleY, true);
      if (milestoneBurst) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);

    for (int i = 0; i < ballCount; i++) {
      if (balls[i].active) {
        setPixel(screenBuf, balls[i].getDrawX(arenaWidth), balls[i].getDrawY(arenaHeight), true);
      }
    }

    flushGamePanels();
  }

  void renderGameOver(byte *screenBuf,
                      int score,
                      int bestScore,
                      bool aiWon,
                      unsigned long elapsedMs,
                      const uint8_t *digitFont) const {
    clearArea(screenBuf);

    if (elapsedMs < 380UL) {
      if (((elapsedMs / 95UL) & 1UL) == 0UL) {
        int flashRow = aiWon ? 0 : (GAME_HEIGHT - 1);
        for (int x = 0; x < GAME_WIDTH; x++) {
          setPixel(screenBuf, x, flashRow, true);
        }
      }
    } else if (elapsedMs < 820UL) {
      int filled = score;
      if (filled > GAME_WIDTH) filled = GAME_WIDTH;
      int progress = (int)(((elapsedMs - 380UL) * (unsigned long)(filled + 1)) / 380UL);
      if (progress > filled) progress = filled;
      for (int x = 0; x < progress; x++) {
        setPixel(screenBuf, x, GAME_HEIGHT - 1, true);
      }
    } else {
      drawCenteredNumber(screenBuf, score, digitFont);
      if ((aiWon || (score > 0 && score >= bestScore)) && ((elapsedMs / 300UL) & 1UL) == 0UL) {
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
// 7. GameEngine: RL Curriculum + Multi-Ball + Smart AI + Manual Mode
// =======================================================================
class GameEngine {
public:
  GameConfig       config;
  BallPhysics      balls[GAME_MAX_BALLS];
  PaddleController paddle;
  GameInput        input;
  QLearningAgent   rlAgent;
  GameRenderer     renderer;

  GameEngine() {}

  void begin(int savedHighScore = 0) {
    input.begin();
    rlAgent.resetBrain();
    aiMode = config.defaultAIMode;
    autoPlay = (aiMode != AI_MANUAL);
    highScore = (savedHighScore >= 0 && savedHighScore <= 9999) ? savedHighScore : 0;
    state = CLOCK_MODE;
    resetCurriculum();
    paddle.reset(config);
    spawnAllActiveBalls();
    score = 0;
    lastScore = 0;
    lastRoundWon = false;
    countdownActive = false;
    highScoreDirty = false;
    lastUpdateMs = millis();
  }

  GameState getState() const   { return state; }
  GameAIMode getAIMode() const { return aiMode; }
  bool isEnabled() const       { return state != CLOCK_MODE; }
  bool isAutoPlay() const      { return aiMode != AI_MANUAL; }
  int getScore() const         { return score; }
  int getHighScore() const     { return highScore; }
  int getLevel() const         { return level; }
  int getActiveBalls() const   { return activeBalls; }
  int getTargetCatches() const { return targetCatches; }
  float getLevelSpeed() const  { return levelSpeed; }
  float getSpeedScale() const  { return balls[0].speedScale; }

  bool getSavedGameModeOn() const { return savedGameModeOn; }
  bool hasRestoredSave() const    { return restoredFromFlash; }

  // Build checksummed snapshot of Q-table + curriculum + mode
  void exportSaveData(RLSaveData &out, bool gameModeCurrentlyOn) const {
    memset(&out, 0, sizeof(out));
    out.magic           = RL_SAVE_MAGIC;
    out.version         = RL_SAVE_VERSION;
    out.qCount          = (uint16_t)RL_TOTAL_Q;
    out.gameModeOn      = gameModeCurrentlyOn ? 1 : 0;
    out.aiMode          = (uint8_t)aiMode;
    out.activeBalls     = (uint8_t)activeBalls;
    out.consecutiveWins = (uint8_t)consecutiveWins;
    out.level           = level;
    out.targetCatches   = targetCatches;
    out.highScore       = highScore;
    out.levelSpeed      = levelSpeed;
    out.paddleWidth     = (uint8_t)config.paddleWidth;
    out.gravity         = config.gravity;
    out.paddleMoveSpeed = config.paddleMoveSpeed;
    out.alpha           = rlAgent.alpha;
    out.episodes        = rlAgent.episodes;
    out.wins            = rlAgent.wins;
    out.totalCatches    = rlAgent.totalCatches;
    out.epsilon         = rlAgent.epsilon;
    out.avgReward       = rlAgent.avgReward;
    out.lastEpReward    = rlAgent.lastEpReward;
    rlAgent.exportQTable(out.qTable);
    out.checksum = rlComputeChecksum((const uint8_t *)&out, sizeof(RLSaveData) - sizeof(uint32_t));
  }

  // Validate checksum & bounds before restoring; returns false if blank/corrupted
  bool importSaveData(const RLSaveData &in) {
    if (in.magic != RL_SAVE_MAGIC || in.version != RL_SAVE_VERSION || in.qCount != RL_TOTAL_Q) {
      return false;
    }
    uint32_t expected = rlComputeChecksum((const uint8_t *)&in, sizeof(RLSaveData) - sizeof(uint32_t));
    if (in.checksum != expected) {
      return false;
    }

    savedGameModeOn = (in.gameModeOn != 0);
    aiMode = (in.aiMode <= (uint8_t)AI_RL) ? (GameAIMode)in.aiMode : AI_RL;
    autoPlay = (aiMode != AI_MANUAL);

    level = (in.level >= 1 && in.level <= 9999) ? in.level : 1;
    activeBalls = (in.activeBalls >= 1 && in.activeBalls <= GAME_MAX_BALLS) ? in.activeBalls : 1;
    consecutiveWins = (in.consecutiveWins < winsToLevelUp) ? in.consecutiveWins : 0;
    targetCatches = (in.targetCatches >= 6 && in.targetCatches <= 9999) ? in.targetCatches : 10;
    levelSpeed = (isfinite(in.levelSpeed) && in.levelSpeed >= config.minSpeedScale && in.levelSpeed <= config.maxSpeedScale)
                   ? in.levelSpeed : 1.0f;
    setPaddleWidthSafe((in.paddleWidth >= 1 && in.paddleWidth <= (GAME_WIDTH - 1)) ? in.paddleWidth : 3);
    ensureBalancedTray();
    setGravitySafe((isfinite(in.gravity) && in.gravity >= 2.0f && in.gravity <= 60.0f) ? in.gravity : 10.5f);
    config.paddleMoveSpeed = (isfinite(in.paddleMoveSpeed) && in.paddleMoveSpeed >= 1.0f && in.paddleMoveSpeed <= 200.0f)
                               ? in.paddleMoveSpeed : 13.0f;
    rlAgent.alpha = (isfinite(in.alpha) && in.alpha >= 0.01f && in.alpha <= 0.50f) ? in.alpha : 0.10f;
    if (in.highScore > highScore && in.highScore <= 9999) {
      highScore = in.highScore;
    }

    rlAgent.episodes     = (in.episodes >= 0) ? in.episodes : 0;
    rlAgent.wins         = (in.wins >= 0) ? in.wins : 0;
    rlAgent.totalCatches = (in.totalCatches >= 0) ? in.totalCatches : 0;
    rlAgent.epsilon      = (isfinite(in.epsilon) && in.epsilon >= rlAgent.minEpsilon && in.epsilon <= 1.0f)
                             ? in.epsilon : 0.85f;
    rlAgent.avgReward    = isfinite(in.avgReward) ? in.avgReward : 0.0f;
    rlAgent.lastEpReward = isfinite(in.lastEpReward) ? in.lastEpReward : 0.0f;
    rlAgent.importQTable(in.qTable);
    rlAgent.resetEpisode();

    spawnAllActiveBalls();
    saveDirty = false;
    saveForceNow = false;
    episodesSinceSave = 0;
    restoredFromFlash = true;
    return true;
  }

  // Load saved RL brain + stage from ESP32 NVS flash (safe across power cuts)
  bool loadFromFlash() {
#if defined(ESP32)
    Preferences prefs;
    if (!prefs.begin(RL_SAVE_NAMESPACE, true)) return false;
    size_t len = prefs.getBytesLength(RL_SAVE_KEY);
    if (len != sizeof(RLSaveData)) {
      prefs.end();
      return false;
    }
    RLSaveData snap;
    size_t readLen = prefs.getBytes(RL_SAVE_KEY, &snap, sizeof(snap));
    prefs.end();
    if (readLen != sizeof(RLSaveData)) return false;
    return importSaveData(snap);
#else
    return false;
#endif
  }

  // Save RL brain + stage immediately to ESP32 NVS flash
  bool saveToFlash(bool gameModeCurrentlyOn) {
#if defined(ESP32)
    RLSaveData snap;
    exportSaveData(snap, gameModeCurrentlyOn);
    Preferences prefs;
    if (!prefs.begin(RL_SAVE_NAMESPACE, false)) return false;
    size_t written = prefs.putBytes(RL_SAVE_KEY, &snap, sizeof(snap));
    prefs.end();
    if (written == sizeof(RLSaveData)) {
      saveDirty = false;
      saveForceNow = false;
      episodesSinceSave = 0;
      lastSaveMs = millis();
      return true;
    }
    return false;
#else
    (void)gameModeCurrentlyOn;
    saveDirty = false;
    saveForceNow = false;
    episodesSinceSave = 0;
    lastSaveMs = millis();
    return true;
#endif
  }

  // Returns true when loop() should persist progress to flash (wear-safe throttling)
  bool consumeSaveRequest(unsigned long nowMs) {
    if (!saveDirty) return false;
    if (saveForceNow) return true;
    if (episodesSinceSave >= 5) return true;
    if ((nowMs - lastSaveMs) >= RL_SAVE_INTERVAL_MS) return true;
    return false;
  }

  void markSaveDirty(bool immediate = false) {
    saveDirty = true;
    if (immediate) saveForceNow = true;
  }

  void setAIMode(GameAIMode mode) {
    aiMode = mode;
    autoPlay = (mode != AI_MANUAL);
    input.reset();
    rlAgent.resetEpisode();
    markSaveDirty(true);
    if (autoPlay) {
      pickNextAiAimOffset();
      if (state == GAME_READY && !countdownActive) {
        beginCountdown(millis());
      }
    }
  }

  void setAutoPlay(bool enable) {
    setAIMode(enable ? AI_RL : AI_MANUAL);
  }

  // Balanced tray-width rules targeting skilled play with high win rates:
  //   1 ball -> min 1, rec 3, max 3
  //   2 balls -> min 2, rec 3, max 4
  //   3 balls -> min 3, rec 4, max 5
  //   4 balls -> min 6, rec 7, max 8  (sweet-spot 7-8 LED tray for >=20% win rate!)
  //   5 balls -> min 6, rec 8, max 9
  int minBalancedTrayWidth(int ballsCount) const {
    if (ballsCount <= 1) return 1;
    if (ballsCount == 2) return 2;
    if (ballsCount == 3) return 3;
    if (ballsCount == 4) return 6;
    if (ballsCount == 5) return 6;
    return 7; // Never turn into a full-screen 15-LED wall
  }

  int recommendedTrayWidth(int ballsCount) const {
    if (ballsCount <= 2) return 3;
    if (ballsCount == 3) return 4;
    if (ballsCount == 4) return 7; // Exact 7-LED sweet spot for 4 balls!
    if (ballsCount == 5) return 8;
    return 9;
  }

  int maxBalancedTrayWidth(int ballsCount) const {
    if (ballsCount <= 3) return ballsCount + 2;
    if (ballsCount == 4) return 8; // Exact 7-8 LED band for 4 balls!
    if (ballsCount == 5) return 9;
    return 10; // Keep at least 6 open columns so high ball counts stay real & readable
  }

  void ensureBalancedTray() {
    int minW = minBalancedTrayWidth(activeBalls);
    int maxW = maxBalancedTrayWidth(activeBalls);
    if (config.paddleWidth < minW) {
      setPaddleWidthSafe(minW);
      aiDecision = "BAL TRAY";
    } else if (config.paddleWidth > maxW) {
      setPaddleWidthSafe(maxW);
      aiDecision = "BAL TRAY";
    }
  }

  void setPaddleWidthSafe(int w) {
    if (w < 1) w = 1;
    if (w > GAME_WIDTH - 1) w = GAME_WIDTH - 1; // 1..15 LEDs (always leaves >=1 gap to play!)
    config.paddleWidth = w;
    paddle.width = w;
    float maxLeft = (float)(config.arenaWidth - w);
    if (paddle.paddleX > maxLeft) paddle.paddleX = maxLeft;
    if (paddle.paddleX < 0.0f) paddle.paddleX = 0.0f;
  }

  void setGravitySafe(float g) {
    if (!isfinite(g)) return;
    if (g < 2.0f) g = 2.0f;
    if (g > 60.0f) g = 60.0f; // Float-safety bound only (no artificial 8.5..16 limit)
    config.gravity = g;
    for (int b = 0; b < GAME_MAX_BALLS; b++) balls[b].setGravity(g);
  }

  void resetCurriculum() {
    level = 1;
    activeBalls = 1;
    levelSpeed = 1.0f;
    targetCatches = 10;
    consecutiveWins = 0;
    consecutiveLosses = 0;
    winsToLevelUp = 2;
    lastLevelUpMs = 0;
    setPaddleWidthSafe(3);
    setGravitySafe(10.5f);
    config.paddleMoveSpeed = 13.0f;
    rlAgent.alpha = 0.10f;
    resetPerfWindow();
    aiDecision = "TRAINING";
  }

  void resetPerfWindow() {
    perfCount = 0;
    perfIndex = 0;
    for (int i = 0; i < RL_WINDOW_SIZE; i++) {
      recentWins[i] = 0;
      recentRatios[i] = 0.0f;
    }
  }

  void resetAIBrain() {
    rlAgent.resetBrain();
    resetCurriculum();
    aiMode = AI_RL;
    autoPlay = true;
    restoredFromFlash = false;
    markSaveDirty(true); // Persist wipe so reboot doesn't resurrect old brain
    if (state != CLOCK_MODE) {
      score = 0;
      lastRoundWon = false;
      paddle.reset(config);
      spawnAllActiveBalls();
      state = GAME_READY;
      beginCountdown(millis());
    }
  }

  // Fast headless RL training burst on ESP32-C3 (does NOT block clock long!)
  void trainHeadlessEpisodes(int episodeCount) {
    if (episodeCount < 1) episodeCount = 1;
    if (episodeCount > 100) episodeCount = 100;

    GameAIMode savedMode = aiMode;
    if (savedMode == AI_MANUAL) savedMode = AI_RL;

    for (int ep = 0; ep < episodeCount; ep++) {
      BallPhysics simBalls[GAME_MAX_BALLS];
      PaddleController simPaddle;
      simPaddle.reset(config);
      spawnBallsInto(simBalls, activeBalls, levelSpeed, simPaddle.getCenterX());
      rlAgent.resetEpisode();

      int epScore = 0;
      bool won = false;
      bool lost = false;
      int rlAction = 1;
      float simFocusX = simPaddle.getCenterX();
      float simDt = 0.02f;
      int decisionEvery = 2; // ~40ms crisp decision cadence (mirrors RL_DECISION_INTERVAL_MS)

      for (int step = 0; step < 2500; step++) {
        int urgentIdx = findMostUrgentBall(simBalls, activeBalls, levelSpeed, epScore, simPaddle.getCenterX());
        const BallPhysics &ub = simBalls[urgentIdx];

        if ((step % decisionEvery) == 0) {
          simFocusX = computeMultiBallFocusX(simBalls, activeBalls, urgentIdx, levelSpeed, epScore);
          float relDx = simFocusX - simPaddle.getCenterX();
          int curState = rlAgent.encodeState(simPaddle.getCenterX(), simFocusX, ub.ballY,
                                             ub.velocityX, ub.velocityY);
          float curAbsDx = fabsf(relDx);

          if (rlAgent.hasPrev) {
            float reward = computeStepReward(rlAgent.prevAbsDx, curAbsDx, ub.ballY);
            rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, reward, curState, false);
          }

          rlAction = rlAgent.chooseAction(curState, relDx);
          rlAgent.hasPrev = true;
          rlAgent.prevState = curState;
          rlAgent.prevAction = rlAction;
          rlAgent.prevAbsDx = curAbsDx;
        }

        applyActionToPaddle(simPaddle, rlAction, simDt, levelSpeed,
                            computeOptimalTrayGear(fabsf(simFocusX - simPaddle.getCenterX()),
                                                   ub.estimateTimeToPaddle(config, levelSpeed, epScore)),
                            simFocusX);

        bool anyHit = false;
        bool anyMiss = false;
        for (int b = 0; b < activeBalls; b++) {
          bool hp = false, hw = false, miss = false;
          simBalls[b].update(simDt, config, simPaddle.paddleX, levelSpeed, epScore, hp, hw, miss);
          if (hp) anyHit = true;
          if (miss) anyMiss = true;
        }

        if (anyHit) {
          epScore++;
          rlAgent.totalCatches++;
          if (epScore > highScore) {
            highScore = epScore;
            highScoreDirty = true;
          }
          if (rlAgent.hasPrev) {
            int postIdx = findMostUrgentBall(simBalls, activeBalls, levelSpeed, epScore, simPaddle.getCenterX());
            const BallPhysics &pb = simBalls[postIdx];
            float pFocusX = computeFocusX(pb, levelSpeed, epScore);
            int ns = rlAgent.encodeState(simPaddle.getCenterX(), pFocusX, pb.ballY,
                                         pb.velocityX, pb.velocityY);
            rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, 10.0f, ns, false);
            rlAgent.prevAbsDx = fabsf(pFocusX - simPaddle.getCenterX());
            rlAgent.prevState = ns;
          }
          if (epScore >= targetCatches) {
            won = true;
            break;
          }
        }

        if (anyMiss) {
          if (rlAgent.hasPrev) {
            rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, -10.0f, rlAgent.prevState, true);
          }
          lost = true;
          break;
        }
      }

      if (!lost && !won && epScore >= targetCatches) won = true;
      onEpisodeFinished(won, epScore);

#if defined(ESP32)
      if ((ep % 5) == 4) yield();
#endif
    }

    // Re-sync live game state cleanly after turbo training burst
    aiMode = savedMode;
    markSaveDirty(true); // Persist immediately after turbo training
    if (state != CLOCK_MODE) {
      paddle.reset(config);
      spawnAllActiveBalls();
      score = 0;
      rlAgent.resetEpisode();
      if (state == GAME_PLAYING) {
        lastUpdateMs = millis();
        lastDecisionMs = 0;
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
        spawnAllActiveBalls();
        score = 0;
        lastRoundWon = false;
        countdownActive = false;
        state = GAME_READY;
        stateEnterMs = millis();
        lastUpdateMs = stateEnterMs;
        lastDecisionMs = 0;
        lastRenderMs = 0;
        lastHitAnimMs = 0;
        pickNextAiAimOffset();
        rlAgent.resetEpisode();
        if (autoPlay) {
          beginCountdown(stateEnterMs);
        }
        renderer.renderReady(screenBuf, countdownActive, 0, config.countdownMs,
                             balls[0].getDrawX(config.arenaWidth),
                             balls[0].getDrawY(config.arenaHeight),
                             paddle.getDrawX(config), paddle.rowY, paddle.width, dig3x8);
      }
    } else {
      state = CLOCK_MODE;
      countdownActive = false;
      input.reset();
      rlAgent.resetEpisode();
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
      if (aiMode == AI_RL) {
        updatePaddleRL(dt, nowMs);
      } else if (aiMode == AI_SMART) {
        updatePaddleSmartAI(dt);
      } else {
        updatePaddleFromInput(dt);
      }
    } else if (state == GAME_READY && aiMode == AI_MANUAL) {
      updatePaddleFromInput(dt);
    }

    switch (state) {
      case GAME_READY:
        balls[0].hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
        for (int b = 1; b < GAME_MAX_BALLS; b++) balls[b].active = false;
        if (countdownActive && (nowMs - stateEnterMs >= config.countdownMs)) {
          state = GAME_PLAYING;
          stateEnterMs = nowMs;
          lastDecisionMs = 0;
          score = 0;
          lastRoundWon = false;
          countdownActive = false;
          rlAgent.resetEpisode();
          spawnAllActiveBalls();
        }
        break;

      case GAME_PLAYING: {
        bool anyHit = false;
        bool anyMiss = false;

        for (int b = 0; b < activeBalls; b++) {
          bool hitPaddle = false;
          bool hitWall = false;
          bool missedBottom = false;

          balls[b].update(dt, config, paddle.paddleX, levelSpeed, score,
                          hitPaddle, hitWall, missedBottom);

          if (hitPaddle) anyHit = true;
          if (missedBottom) anyMiss = true;
        }

        if (anyHit) {
          score++;
          lastScore = score;
          lastHitAnimMs = nowMs;
          pickNextAiAimOffset();
          if (aiMode == AI_RL) {
            rlAgent.totalCatches++;
            if (rlAgent.hasPrev) {
              int postIdx = findMostUrgentBall(balls, activeBalls, levelSpeed, score, paddle.getCenterX());
              const BallPhysics &pb = balls[postIdx];
              float pFocusX = computeFocusX(pb, levelSpeed, score);
              int ns = rlAgent.encodeState(paddle.getCenterX(), pFocusX, pb.ballY,
                                           pb.velocityX, pb.velocityY);
              rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, 10.0f, ns, false);
              rlAgent.prevAbsDx = fabsf(pFocusX - paddle.getCenterX());
              rlAgent.prevState = ns;
            }
          }
          if (score > highScore) {
            highScore = score;
            highScoreDirty = true;
          }

          // AI Win check: mastered this stage! Auto-increase speed / ball count & retrain!
          if (aiMode == AI_RL && score >= targetCatches) {
            lastRoundWon = true;
            onEpisodeFinished(true, score);
            // Keep rally flowing smoothly right into the AI-adjusted stage!
            score = 0;
            spawnAllActiveBalls();
            lastLevelUpMs = nowMs;
            lastDecisionMs = 0;
          }
        }

        if (anyMiss) {
          lastScore = score;
          lastRoundWon = false;
          if (aiMode == AI_RL) {
            if (rlAgent.hasPrev) {
              rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, -10.0f, rlAgent.prevState, true);
            }
            onEpisodeFinished(false, score);
          }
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
          lastRoundWon = false;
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

  void applyTuning(float newGravity, float newBaseSpeed, float newPaddleSpeed = -1.0f) {
    if (isfinite(newGravity) && newGravity >= 2.0f && newGravity <= 60.0f) {
      config.gravity = newGravity;
      for (int b = 0; b < GAME_MAX_BALLS; b++) balls[b].setGravity(newGravity);
    }
    if (isfinite(newBaseSpeed) && newBaseSpeed >= 1.0f && newBaseSpeed <= 30.0f) {
      config.initVelX = newBaseSpeed;
      config.maxVelX = newBaseSpeed * 2.15f;
    }
    if (isfinite(newPaddleSpeed) && newPaddleSpeed >= 1.0f && newPaddleSpeed <= 200.0f) {
      config.paddleMoveSpeed = newPaddleSpeed;
    }
  }

  void resetTuningDefaults() {
    GameConfig defaults;
    config.gravity = defaults.gravity;
    config.initVelX = defaults.initVelX;
    config.maxVelX = defaults.maxVelX;
    config.paddleMoveSpeed = defaults.paddleMoveSpeed;
    for (int b = 0; b < GAME_MAX_BALLS; b++) balls[b].setGravity(defaults.gravity);
  }

  String getStatusJson(bool bucketsEnabled) const {
    float normPaddle = paddle.paddleX / (float)(config.arenaWidth - config.paddleWidth);
    if (normPaddle < 0.0f) normPaddle = 0.0f;
    if (normPaddle > 1.0f) normPaddle = 1.0f;

    int winPct = (rlAgent.episodes > 0) ? ((rlAgent.wins * 100) / rlAgent.episodes) : 0;
    float pSpeedScale = (levelSpeed > 1.0f) ? (1.0f + (levelSpeed - 1.0f) * 0.85f) : (0.90f + 0.10f * levelSpeed);
    float effTraySpeed = config.paddleMoveSpeed * pSpeedScale * currentTrayGear;
    const char *actionLabel = (currentRlAction == 0) ? "LEFT" : ((currentRlAction == 2) ? "RIGHT" : "STAY");

    String json;
    json.reserve(640);
    json += "{";
    json += "\"enabled\":" + String(isEnabled() ? "true" : "false") + ",";
    json += "\"autoPlay\":" + String(autoPlay ? "true" : "false") + ",";
    json += "\"aiMode\":\"" + String(gameAIModeToString(aiMode)) + "\",";
    json += "\"buckets\":" + String(bucketsEnabled ? "true" : "false") + ",";
    json += "\"state\":\"" + String(gameStateToString(state)) + "\",";
    json += "\"countdown\":" + String(countdownActive ? "true" : "false") + ",";
    json += "\"score\":" + String(score) + ",";
    json += "\"target\":" + String(targetCatches) + ",";
    json += "\"best\":" + String(highScore) + ",";
    json += "\"level\":" + String(level) + ",";
    json += "\"balls\":" + String(activeBalls) + ",";
    json += "\"winsReq\":" + String(winsToLevelUp) + ",";
    json += "\"winStreak\":" + String(consecutiveWins) + ",";
    json += "\"speed\":" + String(levelSpeed, 2) + ",";
    json += "\"gravity\":" + String(config.gravity, 1) + ",";
    json += "\"baseSpeed\":" + String(config.initVelX, 1) + ",";
    json += "\"paddleSpeed\":" + String(config.paddleMoveSpeed, 1) + ",";
    json += "\"trayGear\":" + String(currentTrayGear, 2) + ",";
    json += "\"trayEffSpd\":" + String(effTraySpeed, 1) + ",";
    json += "\"trayAction\":\"" + String(actionLabel) + "\",";
    json += "\"urgentBall\":" + String(lastUrgentIdx + 1) + ",";
    json += "\"reboundBlend\":" + String(lastReboundBlendPct) + ",";
    json += "\"paddleW\":" + String(config.paddleWidth) + ",";
    json += "\"minTrayW\":" + String(minBalancedTrayWidth(activeBalls)) + ",";
    json += "\"alpha\":" + String(rlAgent.alpha, 3) + ",";
    json += "\"gamma\":" + String(rlAgent.gamma, 2) + ",";
    json += "\"paddle\":" + String((int)roundf(normPaddle * 100.0f)) + ",";
    json += "\"ballX\":" + String(balls[0].ballX, 2) + ",";
    json += "\"ballY\":" + String(balls[0].ballY, 2) + ",";
    json += "\"ep\":" + String(rlAgent.episodes) + ",";
    json += "\"aiWins\":" + String(rlAgent.wins) + ",";
    json += "\"totalCatches\":" + String(rlAgent.totalCatches) + ",";
    json += "\"winRate\":" + String(winPct) + ",";
    json += "\"eps\":" + String(rlAgent.epsilon, 3) + ",";
    json += "\"knowledge\":" + String(rlAgent.getKnowledgePercent()) + ",";
    json += "\"avgR\":" + String(rlAgent.avgReward, 1) + ",";
    json += "\"lastEpR\":" + String(rlAgent.lastEpReward, 1) + ",";
    json += "\"aiDecision\":\"" + String(aiDecision) + "\",";
    json += "\"saveBytes\":" + String((int)sizeof(RLSaveData)) + ",";
    json += "\"saved\":" + String(restoredFromFlash ? "true" : "false");
    json += "}";
    return json;
  }

private:
  GameState  state = CLOCK_MODE;
  GameAIMode aiMode = AI_RL;
  bool       autoPlay = true;

  // Curriculum progression (automatically raised when AI wins!)
  int   level             = 1;
  int   activeBalls       = 1;
  float levelSpeed        = 1.0f;
  int   targetCatches     = 10;
  int   consecutiveWins   = 0;
  int   consecutiveLosses = 0;
  int   winsToLevelUp     = 2;

  // Sliding performance window so the AI decides optimal speed & ball count up/down
  uint8_t     recentWins[RL_WINDOW_SIZE]   = {0};
  float       recentRatios[RL_WINDOW_SIZE] = {0.0f};
  int         perfCount                    = 0;
  int         perfIndex                    = 0;
  const char *aiDecision                   = "TRAINING";

  int   currentRlAction     = 1;
  int   lastUrgentIdx       = 0;
  int   lastReboundBlendPct = 45;
  int   upLeverStep         = 0; // Fairly rotates BALL+1, TRAY-1, SPEED UP, GRAV UP, TRAY SPD DN
  float currentTrayGear     = 1.0f; // Continuous AI tray speed multiplier (no 3-stage limit!)
  float aiAimOffset     = 0.0f;
  float aiTargetX       = 6.5f;

  // Zero-overshoot proportional continuous speed multiplier based on distance & arrival urgency
  float computeOptimalTrayGear(float absDx, float timeToPaddle) const {
    if (absDx <= 0.30f) return 0.25f;
    float tSafe = (timeToPaddle > 0.06f) ? timeToPaddle : 0.06f;
    float neededSpeed = absDx / (tSafe * 10.0f);
    float distCruise = 0.30f + absDx * 0.28f;
    float gear = fmaxf(distCruise, neededSpeed);
    if (gear < 0.20f) gear = 0.20f;
    if (gear > 8.0f)  gear = 8.0f; // Float-safety bound only
    return gear;
  }

  bool  countdownActive = false;
  bool  lastRoundWon    = false;
  int   score           = 0;
  int   lastScore       = 0;
  int   highScore       = 0;
  bool  highScoreDirty  = false;

  unsigned long stateEnterMs   = 0;
  unsigned long lastUpdateMs   = 0;
  unsigned long lastDecisionMs = 0;
  unsigned long lastRenderMs   = 0;
  unsigned long lastHitAnimMs  = 0;
  unsigned long lastLevelUpMs  = 0;

  // Flash persistence state (wear-safe throttling)
  bool          savedGameModeOn   = false;
  bool          restoredFromFlash = false;
  bool          saveDirty         = false;
  bool          saveForceNow      = false;
  int           episodesSinceSave = 0;
  unsigned long lastSaveMs        = 0;

  void pickNextAiAimOffset() {
    aiAimOffset = ((float)random(-70, 71) / 100.0f);
  }

  void spawnBallsInto(BallPhysics *arr, int count, float spdMult, float baseCenterX) {
    for (int i = 0; i < GAME_MAX_BALLS; i++) arr[i].active = false;
    if (count < 1) count = 1;
    if (count > GAME_MAX_BALLS) count = GAME_MAX_BALLS;

    // Uniformly spread X & vertical arc phase across all count balls so 5+ balls juggle smoothly
    for (int i = 0; i < count; i++) {
      float startX;
      float startY;
      if (count == 1) {
        startX = baseCenterX;
        startY = (float)config.paddleY - 1.5f;
      } else {
        float frac = (float)i / (float)(count - 1);
        float phase = (float)i / (float)count;
        startX = 1.5f + frac * (float)(config.arenaWidth - 3);
        startY = 0.8f + phase * 4.4f;
      }
      float dir = ((i & 1) == 0) ? 1.0f : -1.0f;
      if (i == 0 && random(0, 2) == 0) dir = -dir;
      arr[i].reset(config, startX, startY, spdMult, dir);
      if (count >= 2) {
        float phase = (float)i / (float)count;
        arr[i].velocityY = (-9.5f + phase * 11.0f) * spdMult;
      }
    }
  }

  void spawnAllActiveBalls() {
    spawnBallsInto(balls, activeBalls, levelSpeed, paddle.getCenterX());
  }

  // Pick most urgent ball using time-to-impact + horizontal distance tie-break
  int findMostUrgentBall(const BallPhysics *arr, int count, float spdMult, int curScore, float paddleCenterX) const {
    int bestIdx = 0;
    float bestScore = 9999.0f;
    for (int i = 0; i < count; i++) {
      if (!arr[i].active) continue;
      float t = arr[i].estimateTimeToPaddle(config, spdMult, curScore);
      float distPenalty = fabsf(arr[i].ballX - paddleCenterX) * 0.012f; // Subtle optimal tie-break
      float urgency = t + distPenalty;
      if (urgency < bestScore) {
        bestScore = urgency;
        bestIdx = i;
      }
    }
    return bestIdx;
  }

  // Exact interval-intersection multi-ball lookahead:
  //   - If Ball #1 and Ball #2 can BOTH be caught from one spot, center strictly between them.
  //   - Otherwise catch Ball #1 at the safe outer edge tilted closest to Ball #2!
  //   - When Ball #1 is still far away, pre-position smoothly toward the weighted pair centroid.
  float computeMultiBallFocusX(const BallPhysics *arr, int count, int urgentIdx, float spdMult, int curScore) const {
    const BallPhysics &b1 = arr[urgentIdx];
    float t1 = b1.estimateTimeToPaddle(config, spdMult, curScore);
    float x1 = b1.predictLandingX(config, spdMult, curScore);
    if (count < 2) return x1;

    int secondIdx = -1;
    float t2 = 9999.0f;
    for (int i = 0; i < count; i++) {
      if (i == urgentIdx || !arr[i].active) continue;
      float ti = arr[i].estimateTimeToPaddle(config, spdMult, curScore);
      if (ti < t2) {
        t2 = ti;
        secondIdx = i;
      }
    }
    if (secondIdx < 0) return x1;

    float x2 = arr[secondIdx].predictLandingX(config, spdMult, curScore);
    float halfSafe = fmaxf(0.0f, ((float)(config.paddleWidth - 1) * 0.5f) + 0.15f);
    float dtGap = fmaxf(0.0f, t2 - t1);

    float target = x1;
    if (fabsf(x2 - x1) <= 2.0f * halfSafe) {
      // Both balls fit inside the tray simultaneously — sit dead-center between them!
      target = (x1 + x2) * 0.5f;
    } else if (dtGap < 1.25f && halfSafe > 0.0f) {
      // Place Ball #1 cleanly on the safe edge nearest Ball #2 to minimize next travel!
      target = (x2 > x1) ? (x1 + halfSafe) : (x1 - halfSafe);
    }

    if (target < 0.0f) target = 0.0f;
    if (target > (float)(config.arenaWidth - 1)) target = (float)(config.arenaWidth - 1);
    return target;
  }

  // Blend current X with bounce-aware predicted X so the RL agent perceives wall rebounds smoothly
  float computeFocusX(const BallPhysics &b, float spdMult, int curScore) const {
    float predX = b.predictLandingX(config, spdMult, curScore);
    if (b.velocityY > 0.0f) {
      return b.ballX * 0.35f + predX * 0.65f; // Descending: focus strongly on true landing zone
    }
    return b.ballX * 0.55f + predX * 0.45f;   // Rising: anticipate rebound early
  }

  float computeStepReward(float oldAbsDx, float newAbsDx, float ballY) const {
    float r = 0.0f;
    if (newAbsDx <= 0.85f) {
      r += (ballY >= 4.5f) ? 0.45f : 0.25f; // Aligned under ball (bonus near bottom!)
    } else if (newAbsDx < oldAbsDx - 0.05f) {
      r += 0.35f; // Moved closer to urgent ball
    } else if (newAbsDx > oldAbsDx + 0.05f) {
      r -= 0.30f; // Moved away from urgent ball
    } else {
      r -= 0.05f;
    }
    return r;
  }

  // Apply RL-chosen direction (LEFT/STAY/RIGHT) with zero-overshoot setpoint clamping
  // so high-speed multi-ball play never jumps past the target ball during a decision frame.
  void applyActionToPaddle(PaddleController &p, int action, float dt, float spdMult,
                           float gear = 1.0f, float targetCenterX = -1.0f) {
    float pSpeedScale = (spdMult > 1.0f) ? (1.0f + (spdMult - 1.0f) * 0.85f) : (0.90f + 0.10f * spdMult);
    pSpeedScale *= gear;
    if (action == 0) {
      p.moveLeft(dt, config, pSpeedScale);
      if (targetCenterX >= 0.0f) {
        float targetLeft = targetCenterX - (float)(p.width - 1) * 0.5f;
        if (p.paddleX < targetLeft) p.paddleX = targetLeft;
      }
    } else if (action == 2) {
      p.moveRight(dt, config, pSpeedScale);
      if (targetCenterX >= 0.0f) {
        float targetLeft = targetCenterX - (float)(p.width - 1) * 0.5f;
        if (p.paddleX > targetLeft) p.paddleX = targetLeft;
      }
    }
  }

  // Adaptive AI Difficulty Director:
  //   NO fixed gameplay cap on speed or ball count!
  //   AI autonomously decides SPEED ↑, BALL +1, SPEED ↓, or BALL -1
  //   to stay in the optimal reinforcement learning challenge zone.
  void onEpisodeFinished(bool won, int epScore) {
    rlAgent.finishEpisode(won);
    episodesSinceSave++;
    saveDirty = true;

    float ratio = (targetCatches > 0) ? ((float)epScore / (float)targetCatches) : 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    recentWins[perfIndex] = won ? 1 : 0;
    recentRatios[perfIndex] = ratio;
    perfIndex = (perfIndex + 1) % RL_WINDOW_SIZE;
    if (perfCount < RL_WINDOW_SIZE) perfCount++;

    int winCount = 0;
    float sumRatio = 0.0f;
    for (int i = 0; i < perfCount; i++) {
      winCount += recentWins[i];
      sumRatio += recentRatios[i];
    }
    float winRate = (perfCount > 0) ? ((float)winCount / (float)perfCount) : 0.0f;
    float avgRatio = (perfCount > 0) ? (sumRatio / (float)perfCount) : 0.0f;

    if (won) {
      consecutiveWins++;
      consecutiveLosses = 0;
      saveForceNow = true; // Always persist AI wins immediately!

      // Stay focused on improving 4-ball win rate (require >= 45% or 5-win streak to advance)
      bool masteryStreak = (consecutiveWins >= 5);
      bool dominatingWindow = (perfCount >= 16 && winRate >= 0.45f);
      if (masteryStreak || dominatingWindow) {
        adaptDifficultyUp(winRate);
      } else {
        aiDecision = "TRAINING";
      }
    } else {
      consecutiveWins = 0;
      consecutiveLosses++;

      // Stay and practice for a full 20-episode window before easing difficulty down
      if (perfCount >= RL_WINDOW_SIZE && winCount == 0 && avgRatio < 0.35f) {
        adaptDifficultyDown(avgRatio);
      } else {
        aiDecision = "TRAINING";
      }
    }
  }

  // Keeps tray speed proportional to game speed so it scales freely at high speeds
  // without overshooting wall-to-wall in a single 70ms RL decision tick.
  void bumpTraySpeedSmooth(float mult, float add) {
    float maxOptimal = fminf(200.0f, 16.0f + levelSpeed * 16.0f);
    config.paddleMoveSpeed = fminf(maxOptimal, config.paddleMoveSpeed * mult + add);
  }

  void adaptDifficultyUp(float winRate) {
    consecutiveWins = 0;
    consecutiveLosses = 0;
    level++;

    int minW = minBalancedTrayWidth(activeBalls);
    int recW = recommendedTrayWidth(activeBalls);

    // PRIORITY 1: Always bring an over-widened tray back toward the balanced size (15->14->...->recW)
    if (config.paddleWidth > recW) {
      setPaddleWidthSafe(config.paddleWidth - 1);
      bumpTraySpeedSmooth(1.03f, 0.1f);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.010f);
      rlAgent.boostExploration(0.18f);
      resetPerfWindow();
      aiDecision = "TRAY -1";
      return;
    }

    // PRIORITY 2 (Main Goal): Increase ball count FIRST, automatically balancing the tray width!
    if (activeBalls < GAME_MAX_BALLS && (activeBalls == 1 || winRate >= 0.35f || upLeverStep == 0)) {
      upLeverStep = (upLeverStep + 1) % 3;
      activeBalls++;
      int newRecW = recommendedTrayWidth(activeBalls);
      if (config.paddleWidth < newRecW) {
        setPaddleWidthSafe(newRecW);
      }
      levelSpeed = fmaxf(0.92f, levelSpeed * 0.92f);
      targetCatches = 10 + activeBalls * 3;
      bumpTraySpeedSmooth(1.05f, 0.2f);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.015f);
      rlAgent.boostExploration(0.24f);
      resetPerfWindow();
      aiDecision = "BALL +1";
      return;
    }

    // PRIORITY 3: Tighten tray width down ONLY to the physically balanced minimum (never impossible!)
    if (config.paddleWidth > minW && winRate >= 0.55f) {
      setPaddleWidthSafe(config.paddleWidth - 1);
      bumpTraySpeedSmooth(1.04f, 0.2f);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.010f);
      rlAgent.boostExploration(0.20f);
      resetPerfWindow();
      aiDecision = "TRAY -1";
      return;
    }

    // PRIORITY 4: Rotate SPEED UP / GRAV UP / TRAY SPD DN
    int lever = upLeverStep % 3;
    upLeverStep = (upLeverStep + 1) % 3;
    if (lever == 1 && config.gravity < 60.0f) {
      setGravitySafe(config.gravity * 1.07f);
      bumpTraySpeedSmooth(1.02f, 0.0f);
      targetCatches += 1;
      rlAgent.boostExploration(0.14f);
      resetPerfWindow();
      aiDecision = "GRAV UP";
    } else if (lever == 2 && config.paddleMoveSpeed > 4.0f && winRate >= 0.60f) {
      config.paddleMoveSpeed = fmaxf(1.0f, config.paddleMoveSpeed * 0.92f);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.010f);
      rlAgent.boostExploration(0.16f);
      resetPerfWindow();
      aiDecision = "TRAY SPD DN";
    } else {
      levelSpeed *= 1.09f;
      if (levelSpeed > config.maxSpeedScale) levelSpeed = config.maxSpeedScale;
      bumpTraySpeedSmooth(1.04f, 0.0f);
      rlAgent.alpha = fmaxf(0.04f, rlAgent.alpha - 0.005f);
      targetCatches += 2;
      rlAgent.boostExploration(0.12f);
      resetPerfWindow();
      aiDecision = "SPEED UP";
    }
  }

  void adaptDifficultyDown(float avgRatio) {
    consecutiveWins = 0;
    consecutiveLosses = 0;

    int minW = minBalancedTrayWidth(activeBalls);
    int maxComfortW = maxBalancedTrayWidth(activeBalls); // Tight skillful cap (e.g. 4 balls -> max 6 LEDs!)

    // RECOVERY PRIORITY 1: Always restore physical balance if tray is too narrow for current ball count!
    if (config.paddleWidth < minW) {
      setPaddleWidthSafe(minW);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.015f);
      rlAgent.boostExploration(0.20f);
      resetPerfWindow();
      aiDecision = "TRAY +1";
    } else if (config.paddleWidth < maxComfortW && avgRatio < 0.35f) {
      // Widen tray comfortably (up to 15 dots on high ball counts) BEFORE dropping a ball
      setPaddleWidthSafe(config.paddleWidth + 1);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.012f);
      rlAgent.boostExploration(0.18f);
      resetPerfWindow();
      aiDecision = "TRAY +1";
    } else if (avgRatio >= 0.22f && config.paddleMoveSpeed < (12.0f * levelSpeed + 8.0f)) {
      config.paddleMoveSpeed = fminf(200.0f, config.paddleMoveSpeed * 1.12f + 0.4f);
      rlAgent.boostExploration(0.16f);
      resetPerfWindow();
      aiDecision = "TRAY SPD UP";
    } else if (levelSpeed > 0.80f) {
      levelSpeed *= 0.90f;
      if (levelSpeed < config.minSpeedScale) levelSpeed = config.minSpeedScale;
      config.paddleMoveSpeed = fmaxf(1.0f, config.paddleMoveSpeed * 0.96f);
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.010f);
      rlAgent.boostExploration(0.18f);
      resetPerfWindow();
      aiDecision = "SPEED DN";
    } else if (config.gravity > 7.5f) {
      setGravitySafe(config.gravity * 0.92f);
      rlAgent.boostExploration(0.16f);
      resetPerfWindow();
      aiDecision = "GRAV DN";
    } else if (activeBalls > 1) {
      // Last resort only after tray is already balanced & speed eased down
      activeBalls--;
      if (level > 1) level--;
      levelSpeed = 0.98f;
      targetCatches = 10 + activeBalls * 3;
      ensureBalancedTray();
      rlAgent.alpha = fminf(0.18f, rlAgent.alpha + 0.015f);
      rlAgent.boostExploration(0.22f);
      resetPerfWindow();
      aiDecision = "BALL -1";
    } else {
      aiDecision = "TRAINING";
    }
  }

  void updatePaddleRL(float dt, unsigned long nowMs) {
    int urgentIdx = findMostUrgentBall(balls, activeBalls, levelSpeed, score, paddle.getCenterX());
    lastUrgentIdx = urgentIdx;
    const BallPhysics &ub = balls[urgentIdx];
    lastReboundBlendPct = (ub.velocityY > 0.0f) ? 65 : 45;
    float liveFocusX = computeMultiBallFocusX(balls, activeBalls, urgentIdx, levelSpeed, score);

    if (lastDecisionMs == 0 || (nowMs - lastDecisionMs >= RL_DECISION_INTERVAL_MS)) {
      lastDecisionMs = nowMs;

      float relDx = liveFocusX - paddle.getCenterX();
      int curState = rlAgent.encodeState(paddle.getCenterX(), liveFocusX, ub.ballY,
                                         ub.velocityX, ub.velocityY);
      float curAbsDx = fabsf(relDx);

      if (rlAgent.hasPrev) {
        float reward = computeStepReward(rlAgent.prevAbsDx, curAbsDx, ub.ballY);
        rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, reward, curState, false);
      }

      currentRlAction = rlAgent.chooseAction(curState, relDx);
      currentTrayGear = computeOptimalTrayGear(curAbsDx, ub.estimateTimeToPaddle(config, levelSpeed, score));
      rlAgent.hasPrev = true;
      rlAgent.prevState = curState;
      rlAgent.prevAction = currentRlAction;
      rlAgent.prevAbsDx = curAbsDx;
    }

    applyActionToPaddle(paddle, currentRlAction, dt, levelSpeed, currentTrayGear, liveFocusX);
  }

  void updatePaddleSmartAI(float dt) {
    int urgentIdx = findMostUrgentBall(balls, activeBalls, levelSpeed, score, paddle.getCenterX());
    lastUrgentIdx = urgentIdx;
    const BallPhysics &ub = balls[urgentIdx];
    lastReboundBlendPct = (ub.velocityY > 0.0f) ? 65 : 45;

    float predictedX = ub.predictLandingX(config, levelSpeed, score);
    float desiredOffset = aiAimOffset;
    if (predictedX < 1.2f && desiredOffset < 0.0f) desiredOffset = 0.0f;
    if (predictedX > (float)(config.arenaWidth - 2) && desiredOffset > 0.0f) desiredOffset = 0.0f;

    float centerTarget = predictedX - desiredOffset;
    aiTargetX = centerTarget - (float)(config.paddleWidth - 1) * 0.5f;

    float maxLeft = (float)(config.arenaWidth - config.paddleWidth);
    if (aiTargetX < 0.0f) aiTargetX = 0.0f;
    if (aiTargetX > maxLeft) aiTargetX = maxLeft;

    float trackScale = (ub.velocityY > 0.0f) ? 1.15f : 0.48f;
    paddle.moveToward(aiTargetX, dt * trackScale, config, levelSpeed);
  }

  void beginCountdown(unsigned long nowMs) {
    countdownActive = true;
    stateEnterMs = nowMs;
    score = 0;
    lastRoundWon = false;
    balls[0].hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
    for (int b = 1; b < GAME_MAX_BALLS; b++) balls[b].active = false;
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
                             balls[0].getDrawX(config.arenaWidth),
                             balls[0].getDrawY(config.arenaHeight),
                             paddle.getDrawX(config), paddle.rowY, paddle.width, dig3x8);
        break;

      case GAME_PLAYING: {
        unsigned long hitAge   = (lastHitAnimMs > 0) ? (nowMs - lastHitAnimMs) : 9999UL;
        unsigned long levelAge = (lastLevelUpMs > 0) ? (nowMs - lastLevelUpMs) : 9999UL;
        bool milestone = (score > 0 && (score % 5) == 0);
        renderer.renderPlayingMulti(screenBuf, balls, activeBalls,
                                    config.arenaWidth, config.arenaHeight,
                                    paddle.getDrawX(config), paddle.rowY, paddle.width,
                                    hitAge, levelAge, milestone);
        break;
      }

      case GAME_OVER:
        renderer.renderGameOver(screenBuf, lastScore, highScore, lastRoundWon,
                                nowMs - stateEnterMs, dig3x8);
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
