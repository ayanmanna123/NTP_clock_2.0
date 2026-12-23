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
//   3. Multi-Ball support (1 -> 2 -> 3 -> 4 -> 5 balls, NO time limits!)
//   4. PaddleController (balanced horizontal-only paddle)
//   5. GameInput (hardware-decoupled web + optional physical GPIO buttons)
//   6. QLearningAgent (on-device tabular Q-Learning Reinforcement Learning)
//   7. GameRenderer (isolated Panels 0..1 renderer via refreshPanelRange)
//   8. GameEngine (state machine + FULL Autonomous Meta-AI Controller)
//      Motive: Achieve 5-ball balancing at MAXIMUM sustainable speed
//      Limits preserved: Ball count (1..5) & Tray size balance per ball count
// =======================================================================

#define GAME_PANEL_START    0
#define GAME_PANEL_COUNT    2
#define GAME_WIDTH          (GAME_PANEL_COUNT * 8) // 16 columns (x = 0..15)
#define GAME_HEIGHT         8                      // 8 rows     (y = 0..7)
#define GAME_CLOCK_START    2                      // Panel 2 (col 16..63, 48 cols)
#define GAME_CLOCK_END      7                      // Panel 7
#define GAME_MAX_BALLS      5                      // Strict 1..5 ball curriculum
#define RL_WINDOW_SIZE      20                     // Rolling mastery window (honest win rate)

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
#define RL_DECISION_INTERVAL_MS 40UL  // Default AI decision cadence (AI adjusts freely 12..80ms!)

// Compact RL state-space dimensions (~1.9 KB RAM total)
#define RL_DX_BINS      9   // Relative paddle->ball X offset (-4..+4)
#define RL_VY_BINS      2   // Rising (0) vs Falling (1)
#define RL_Y_BINS       3   // High (0), Mid (1), Low/Danger (2)
#define RL_VX_BINS      3   // Moving Left (0), Nearly Straight (1), Right (2)
#define RL_NUM_STATES   (RL_DX_BINS * RL_VY_BINS * RL_Y_BINS * RL_VX_BINS) // 162
#define RL_NUM_ACTIONS  3   // 0 = LEFT, 1 = STAY, 2 = RIGHT
#define RL_TOTAL_Q      (RL_NUM_STATES * RL_NUM_ACTIONS) // 486 floats (~1.9 KB)

// Meta-RL Agent 2 state/action space (controls ALL game/physics/brain params!)
//   State = ballCount(5) x perfTier(3) x speedTier(2) = 30 states
//   Actions = 14 full-control actions (0..13)
#define META_BALL_BINS    5
#define META_PERF_BINS    3
#define META_SPD_BINS     2
#define META_NUM_STATES   (META_BALL_BINS * META_PERF_BINS * META_SPD_BINS) // 30
#define META_NUM_ACTIONS  14
#define META_TOTAL_Q      (META_NUM_STATES * META_NUM_ACTIONS) // 420 floats (~1.6 KB)
#define META_WINDOW_EPS   5  // Meta-RL observes performance over 5 episodes per decision

#define RL_SAVE_NAMESPACE   "rlgame"
#define RL_SAVE_KEY         "state"
#define RL_SAVE_MAGIC       0x524C4731UL // "RLG1"
#define RL_SAVE_VERSION     6
#define RL_SAVE_INTERVAL_MS 20000UL      // Min flash write interval during live play

// Checksummed snapshot persisted in ESP32 NVS flash across power cuts
struct RLSaveData {
  uint32_t magic;
  uint16_t version;
  uint16_t qCount;

  uint8_t  gameModeOn;       // 1 = automatically resume Game Mode on boot
  uint8_t  aiMode;           // 0=manual, 1=smart, 2=rl
  uint8_t  activeBalls;      // 1..5
  uint8_t  consecutiveWins;
  int32_t  level;
  int32_t  targetCatches;
  int32_t  highScore;
  float    levelSpeed;

  // Full autonomous AI parameters (ALL controllable by AI!)
  uint8_t  paddleWidth;      // Balanced per activeBalls
  uint8_t  reboundBlendPct;  // 0..100 AI predictive lookahead blend
  uint8_t  steeringAuthPct;  // 0..100 AI predictive steering authority
  uint8_t  decisionMs;       // 12..80 AI reaction cadence (ms)
  float    gravity;
  float    paddleMoveSpeed;
  float    alpha;
  float    gamma;
  float    minEpsilon;
  float    decayFactor;
  float    initVelX;
  float    maxVelX;
  float    initVelY;
  float    minBounceVelY;
  float    maxBounceVelY;
  float    wallDamping;
  float    randomVariation;
  float    speedScalePerHit;

  // Telemetry / records (NO time-limit gates)
  uint32_t stagePlaySec;
  uint32_t stageEpisodes;
  float    maxAchievedSpeed;
  float    best5BallSpeed;
  float    bestFitness;

  int32_t  episodes;
  int32_t  wins;
  int32_t  totalCatches;
  float    epsilon;
  float    avgReward;
  float    lastEpReward;

  float    qTable[RL_TOTAL_Q];
  uint8_t  visitCount[RL_TOTAL_Q];     // Saturating 0..255 visit count (Agent 1)
  float    metaQTable[META_TOTAL_Q];   // Meta-RL Q-table (Agent 2: full env control)
  uint8_t  metaVisits[META_TOTAL_Q];   // Saturating 0..255 visit count (Agent 2)
  int32_t  metaDecisions;
  float    metaEpsilon;
  float    metaAvgReward;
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
  unsigned long autoRestartMs = 2100UL; // Readable score display (~1.3s digits) before next RL episode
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
    speedScale = (speedMult < cfg.minSpeedScale) ? cfg.minSpeedScale
               : ((speedMult > cfg.maxSpeedScale) ? cfg.maxSpeedScale : speedMult);
    paddleCooldown = 0.0f;
    verticalBounceCount = 0;

    ballX = constrainFloat(startX, 1.0f, (float)(cfg.arenaWidth - 2));
    ballY = constrainFloat(startY, 0.5f, (float)cfg.paddleY - 1.2f);

    float dir = (dirSign != 0.0f) ? (dirSign > 0.0f ? 1.0f : -1.0f)
                                  : ((random(0, 2) == 0) ? -1.0f : 1.0f);
    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;
    float gScale = gravityVelScale(gravity);
    velocityX = (dir * cfg.initVelX + jitter) * speedScale;
    velocityY = cfg.initVelY * speedScale * gScale;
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

    // Keep each airborne ball on a consistent constant-gravity parabola;
    // update its speedScale on paddle bounce (no mid-air arc shrinkage!)
    if (!isfinite(speedScale) || speedScale < 0.25f) {
      speedScale = (levelSpeedMult < 0.25f) ? 0.25f : levelSpeedMult;
    }
    const float effectiveGravity = gravity * speedScale * speedScale;

    if (paddleCooldown > 0.0f) {
      paddleCooldown -= deltaTime;
      if (paddleCooldown < 0.0f) paddleCooldown = 0.0f;
    }

    float speedEst = fmaxf(fabsf(velocityX), fabsf(velocityY) + effectiveGravity * deltaTime);
    int steps = (int)ceilf((speedEst * deltaTime) / 0.22f);
    if (steps < 1) steps = 1;
    if (steps > 64) steps = 64;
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
        ballX = constrainFloat(-ballX, minX, maxX);
        velocityX = fabsf(velocityX) * cfg.wallDamping;
        float minVx = 1.2f * speedScale;
        if (velocityX < minVx) velocityX = minVx;
        hitWall = true;
      } else if (ballX > maxX) {
        ballX = constrainFloat(2.0f * maxX - ballX, minX, maxX);
        velocityX = -fabsf(velocityX) * cfg.wallDamping;
        float minVx = 1.2f * speedScale;
        if (velocityX > -minVx) velocityX = -minVx;
        hitWall = true;
      }

      if (ballY < minY) {
        ballY = constrainFloat(-ballY, minY, (float)cfg.paddleY);
        velocityY = fabsf(velocityY) * cfg.wallDamping;
        float minVy = 1.5f * speedScale;
        if (velocityY < minVy) velocityY = minVy;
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
          float nextScale = levelSpeedMult + (float)(score + 1) * cfg.speedScalePerHit;
          if (nextScale < 0.25f) nextScale = 0.25f;
          if (nextScale > cfg.maxSpeedScale) nextScale = cfg.maxSpeedScale;
          speedScale = nextScale;

          ballX = constrainFloat(hitX, minX, maxX);
          ballY = paddlePlaneY - 0.02f;
          applyPaddleBounce(cfg, paddleX, hitX);
          paddleCooldown = constrainFloat(0.08f / fmaxf(1.0f, speedScale), 0.006f, 0.08f);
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
    (void)score;
    float localScale = (isfinite(speedScale) && speedScale >= 0.25f) ? speedScale : levelSpeedMult;
    if (localScale > cfg.maxSpeedScale) localScale = cfg.maxSpeedScale;
    float effG = gravity * localScale * localScale;
    if (effG < 0.0001f) effG = 0.0001f;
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
          float minVy = 1.5f * localScale;
          if (vyAfter < minVy) vyAfter = minVy;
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
    (void)score;
    float localScale = (isfinite(speedScale) && speedScale >= 0.25f) ? speedScale : levelSpeedMult;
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
    const float simDt = constrainFloat(0.015f / fmaxf(1.0f, localScale * 0.6f), 0.0015f, 0.015f);

    if (simVy > 0.0f && simY >= paddlePlaneY) {
      return constrainFloat(simX, minX, maxX);
    }

    for (int i = 0; i < 400; i++) {
      simVy += effG * simDt;
      simX += simVx * simDt;
      simY += simVy * simDt;

      if (simX < minX) {
        simX = constrainFloat(-simX, minX, maxX);
        simVx = fabsf(simVx) * cfg.wallDamping;
        float minVx = 1.2f * localScale;
        if (simVx < minVx) simVx = minVx;
      } else if (simX > maxX) {
        simX = constrainFloat(2.0f * maxX - simX, minX, maxX);
        simVx = -fabsf(simVx) * cfg.wallDamping;
        float minVx = 1.2f * localScale;
        if (simVx > -minVx) simVx = -minVx;
      }

      if (simY < minY) {
        simY = constrainFloat(-simY, minY, (float)cfg.paddleY);
        simVy = fabsf(simVy) * cfg.wallDamping;
        float minVy = 1.5f * localScale;
        if (simVy < minVy) simVy = minVy;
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

  static float gravityVelScale(float g) {
    if (!isfinite(g) || g <= 0.0f) return 1.0f;
    return constrainFloat(sqrtf(g / 10.5f), 0.50f, 2.50f);
  }

  void applyPaddleBounce(const GameConfig &cfg, float paddleX, float hitX) {
    float paddleCenter = paddleX + (float)(cfg.paddleWidth - 1) * 0.5f;
    float halfSpan = (float)cfg.paddleWidth * 0.5f;
    float offset = constrainFloat((hitX - paddleCenter) / halfSpan, -1.0f, 1.0f);

    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;
    float targetVx = offset * (cfg.maxVelX * 0.78f * speedScale) + velocityX * 0.22f + jitter;
    float maxScaledVx = cfg.maxVelX * speedScale;
    targetVx = constrainFloat(targetVx, -maxScaledVx, maxScaledVx);

    if (fabsf(targetVx) < 0.85f * speedScale) {
      verticalBounceCount++;
      if (verticalBounceCount >= 2) {
        targetVx = ((random(0, 2) == 0) ? -1.0f : 1.0f) * (1.8f * speedScale + fabsf(jitter));
        verticalBounceCount = 0;
      }
    } else {
      verticalBounceCount = 0;
    }

    float edgeFactor = fabsf(offset);
    float baseVy = cfg.maxBounceVelY - edgeFactor * (cfg.maxBounceVelY - cfg.minBounceVelY);
    velocityX = targetVx;
    velocityY = -(baseVy * speedScale * gravityVelScale(gravity));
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
  float alpha       = 0.12f; // Steady proper Q-learning rate
  float gamma       = 0.95f; // Long horizon for full ball arcs
  float epsilon     = 0.95f; // Starts nearly random (genuine trial & error!)
  float minEpsilon  = 0.04f; // Always keeps refining
  float decayFactor = 0.992f; // Slow, proper exploration decay (~300+ ep to settle)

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
        visitCount[s][a] = 0;
      }
    }
    epsilon = 0.95f;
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

  // Maturity- & coverage-aware exploration boost so Q-table fills uniformly
  void boostExploration(float floorEps) {
    int covPct = getCoveragePercent();
    float scale = 1.0f;
    if (covPct >= 92)      scale = 0.35f;
    else if (covPct >= 75) scale = 0.65f;
    float scaledFloor = floorEps * scale;
    if (scaledFloor < minEpsilon) scaledFloor = minEpsilon;
    if (epsilon < scaledFloor) {
      epsilon = scaledFloor;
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

  // Epsilon-greedy + least-visited uniform action selection & UCB bonus
  // 100% pure Q-table decision (NO hardcoded deadband override!)
  int chooseAction(int state, float relDx = 99.0f) const {
    (void)relDx;
    if (state < 0) state = 0;
    if (state >= RL_NUM_STATES) state = RL_NUM_STATES - 1;

    // During exploration, prefer the least-visited action to spread data uniformly!
    float r = (float)random(0, 1000) / 1000.0f;
    if (r < epsilon) {
      uint8_t minV = visitCount[state][0];
      if (visitCount[state][1] < minV) minV = visitCount[state][1];
      if (visitCount[state][2] < minV) minV = visitCount[state][2];
      int cands[RL_NUM_ACTIONS];
      int n = 0;
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        if (visitCount[state][a] == minV) cands[n++] = a;
      }
      return cands[random(0, n)];
    }

    // Small UCB intrinsic curiosity bonus so unvisited state-actions get sampled uniformly
    float totalV = (float)(visitCount[state][0] + visitCount[state][1] + visitCount[state][2]) + 1.0f;
    float logT = logf(totalV + 1.0f);
    float bestScore = -1e9f;
    int bestAction = 1;
    for (int a = 0; a < RL_NUM_ACTIONS; a++) {
      float ucb = 0.25f * sqrtf(logT / ((float)visitCount[state][a] + 1.0f));
      float score = qTable[state][a] + ucb;
      if (score > bestScore) {
        bestScore = score;
        bestAction = a;
      }
    }
    return bestAction;
  }

  void learn(int state, int action, float reward, int nextState, bool terminal) {
    if (state < 0 || state >= RL_NUM_STATES || action < 0 || action >= RL_NUM_ACTIONS) return;

    if (visitCount[state][action] < 255) visitCount[state][action]++;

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

  // % of (state, action) pairs visited at least once
  int getCoveragePercent() const {
    int visited = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        if (visitCount[s][a] >= 1) visited++;
      }
    }
    return (visited * 100) / (RL_NUM_STATES * RL_NUM_ACTIONS);
  }

  // % of (state, action) pairs visited at least 5 times (uniformity metric)
  int getUniformityPercent() const {
    int balanced = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        if (visitCount[s][a] >= 5) balanced++;
      }
    }
    return (balanced * 100) / (RL_NUM_STATES * RL_NUM_ACTIONS);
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

  void exportVisits(uint8_t *outBuf) const {
    int idx = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        outBuf[idx++] = visitCount[s][a];
      }
    }
  }

  void importVisits(const uint8_t *inBuf) {
    int idx = 0;
    for (int s = 0; s < RL_NUM_STATES; s++) {
      for (int a = 0; a < RL_NUM_ACTIONS; a++) {
        visitCount[s][a] = inBuf[idx++];
      }
    }
  }

private:
  float   qTable[RL_NUM_STATES][RL_NUM_ACTIONS];
  uint8_t visitCount[RL_NUM_STATES][RL_NUM_ACTIONS];
};

// =======================================================================
// 5B. MetaQLearningAgent: Real On-Device Tabular Q-Learning for FULL Control
//     - Controls ALL game/physics/tray/ball/RL parameters via reward ONLY
//     - NO hardcoded if/else curriculum deciding BALL +1 / SPEED UP / TRAY
//     - 30 states x 14 actions = 420 floats (~1.6 KB RAM)
// =======================================================================
class MetaQLearningAgent {
public:
  float alpha       = 0.18f;
  float gamma       = 0.92f;
  float epsilon     = 0.90f;
  float minEpsilon  = 0.08f;
  float decayFactor = 0.996f;

  int   decisions   = 0;
  float avgReward   = 0.0f;
  bool  hasPrev     = false;
  int   prevState   = 0;
  int   prevAction  = 0;
  float prevFitness = 0.0f;

  MetaQLearningAgent() { reset(); }

  void reset() {
    for (int s = 0; s < META_NUM_STATES; s++) {
      for (int a = 0; a < META_NUM_ACTIONS; a++) {
        qTable[s][a] = 0.0f;
        visits[s][a] = 0;
      }
    }
    epsilon = 0.90f;
    decisions = 0;
    avgReward = 0.0f;
    hasPrev = false;
    prevState = 0;
    prevAction = 0;
    prevFitness = 0.0f;
  }

  int encodeState(int activeBalls, float avgRatio, float winRate, float levelSpeed) const {
    int bBin = activeBalls - 1;
    if (bBin < 0) bBin = 0;
    if (bBin >= META_BALL_BINS) bBin = META_BALL_BINS - 1;

    float perf = winRate * 0.6f + avgRatio * 0.4f;
    int pBin = (perf < 0.35f) ? 0 : ((perf < 0.70f) ? 1 : 2);
    int sBin = (levelSpeed < 2.0f) ? 0 : 1;
    return (bBin * META_PERF_BINS + pBin) * META_SPD_BINS + sBin;
  }

  int chooseAction(int state) const {
    if (state < 0) state = 0;
    if (state >= META_NUM_STATES) state = META_NUM_STATES - 1;

    float r = (float)random(0, 1000) / 1000.0f;
    if (r < epsilon) {
      // Uniform least-visited action selection
      uint8_t minV = visits[state][0];
      for (int a = 1; a < META_NUM_ACTIONS; a++) {
        if (visits[state][a] < minV) minV = visits[state][a];
      }
      int cands[META_NUM_ACTIONS];
      int n = 0;
      for (int a = 0; a < META_NUM_ACTIONS; a++) {
        if (visits[state][a] == minV) cands[n++] = a;
      }
      return cands[random(0, n)];
    }

    float totalV = 1.0f;
    for (int a = 0; a < META_NUM_ACTIONS; a++) totalV += (float)visits[state][a];
    float logT = logf(totalV + 1.0f);

    float bestScore = -1e9f;
    int bestAction = 0;
    for (int a = 0; a < META_NUM_ACTIONS; a++) {
      float ucb = 0.60f * sqrtf(logT / ((float)visits[state][a] + 1.0f));
      float sc = qTable[state][a] + ucb;
      if (sc > bestScore) {
        bestScore = sc;
        bestAction = a;
      }
    }
    return bestAction;
  }

  void learn(int state, int action, float reward, int nextState) {
    if (state < 0 || state >= META_NUM_STATES || action < 0 || action >= META_NUM_ACTIONS) return;
    if (visits[state][action] < 255) visits[state][action]++;

    float maxNextQ = qTable[nextState][0];
    for (int a = 1; a < META_NUM_ACTIONS; a++) {
      if (qTable[nextState][a] > maxNextQ) maxNextQ = qTable[nextState][a];
    }
    float target = reward + gamma * maxNextQ;
    qTable[state][action] += alpha * (target - qTable[state][action]);

    decisions++;
    if (decisions == 1) avgReward = reward;
    else avgReward = avgReward * 0.90f + reward * 0.10f;

    epsilon *= decayFactor;
    if (epsilon < minEpsilon) epsilon = minEpsilon;
  }

  int getCoveragePercent() const {
    int seen = 0;
    for (int s = 0; s < META_NUM_STATES; s++) {
      for (int a = 0; a < META_NUM_ACTIONS; a++) {
        if (visits[s][a] >= 1) seen++;
      }
    }
    return (seen * 100) / META_TOTAL_Q;
  }

  void exportQ(float *outBuf) const {
    int idx = 0;
    for (int s = 0; s < META_NUM_STATES; s++)
      for (int a = 0; a < META_NUM_ACTIONS; a++) outBuf[idx++] = qTable[s][a];
  }

  void importQ(const float *inBuf) {
    int idx = 0;
    for (int s = 0; s < META_NUM_STATES; s++) {
      for (int a = 0; a < META_NUM_ACTIONS; a++) {
        float v = inBuf[idx++];
        if (!isfinite(v) || v > 500.0f || v < -500.0f) v = 0.0f;
        qTable[s][a] = v;
      }
    }
  }

  void exportVisits(uint8_t *outBuf) const {
    int idx = 0;
    for (int s = 0; s < META_NUM_STATES; s++)
      for (int a = 0; a < META_NUM_ACTIONS; a++) outBuf[idx++] = visits[s][a];
  }

  void importVisits(const uint8_t *inBuf) {
    int idx = 0;
    for (int s = 0; s < META_NUM_STATES; s++)
      for (int a = 0; a < META_NUM_ACTIONS; a++) visits[s][a] = inBuf[idx++];
  }

  static const char *actionName(int a) {
    switch (a) {
      case 0:  return "HOLD";
      case 1:  return "BALL +1";
      case 2:  return "BALL -1";
      case 3:  return "SPEED UP";
      case 4:  return "SPEED DN";
      case 5:  return "TRAY -1";
      case 6:  return "TRAY +1";
      case 7:  return "GRAV UP";
      case 8:  return "GRAV DN";
      case 9:  return "TRAY SPD+";
      case 10: return "TRAY SPD-";
      case 11: return "VX/ARC+";
      case 12: return "VX/ARC-";
      case 13: return "RL TUNE";
      default: return "HOLD";
    }
  }

private:
  float   qTable[META_NUM_STATES][META_NUM_ACTIONS];
  uint8_t visits[META_NUM_STATES][META_NUM_ACTIONS];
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

  // Pick the largest matching clock-style font that fits cleanly inside 16 columns:
  //   0..99   -> dig6x8 (exact clock font! 1 digit=6px, 2 digits=13px)
  //   100..999 -> dig4x8 (3 digits=14px)
  //   1000+   -> dig3x8 (4 digits=15px)
  const uint8_t *pickClockScoreFont(int number, const uint8_t *fallbackFont) const {
    (void)fallbackFont;
    if (number < 100)  return dig6x8;
    if (number < 1000) return dig4x8;
    return dig3x8;
  }

  void renderReady(byte *screenBuf,
                   bool countdownActive,
                   unsigned long countdownElapsedMs,
                   unsigned long countdownTotalMs,
                   int ballX, int ballY,
                   int paddleDrawX, int paddleY, int paddleWidth,
                   const uint8_t *digitFont) const {
    (void)digitFont;
    clearArea(screenBuf);

    if (!countdownActive) {
      drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
      setPixel(screenBuf, ballX, ballY, true);
      if (((millis() / 450UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    } else {
      // During 3-2-1 countdown: hide tray completely & show full-size clock font (dig6x8)!
      unsigned long stepMs = countdownTotalMs / 3UL;
      if (stepMs < 1UL) stepMs = 1UL;
      int num = 3 - (int)(countdownElapsedMs / stepMs);
      if (num < 1) num = 1;
      if (num > 3) num = 3;

      unsigned long inStep = countdownElapsedMs % stepMs;
      if (inStep < stepMs - 70UL) {
        drawCenteredNumber(screenBuf, num, dig6x8);
      }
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

  // Full-size clock-font score display (NO tray, NO bottom bar obstructing digits!):
  //   0..220ms: brief flash (row 0 on win, row 7 on miss)
  //   220ms+:   full-size centered clock font (dig6x8 for 0..99, dig4x8 for 100..999)
  //             + subtle top-corner blink on win / new best score
  void renderGameOver(byte *screenBuf,
                      int score,
                      int bestScore,
                      bool aiWon,
                      unsigned long elapsedMs,
                      const uint8_t *digitFont,
                      int target = 0) const {
    (void)target;
    clearArea(screenBuf);

    if (elapsedMs < 220UL) {
      if (((elapsedMs / 75UL) & 1UL) == 0UL) {
        int flashRow = aiWon ? 0 : (GAME_HEIGHT - 1);
        for (int x = 0; x < GAME_WIDTH; x++) {
          setPixel(screenBuf, x, flashRow, true);
        }
      }
    } else {
      const uint8_t *scoreFont = pickClockScoreFont(score, digitFont);
      drawCenteredNumber(screenBuf, score, scoreFont);

      if ((aiWon || (score > 0 && score >= bestScore)) && ((elapsedMs / 300UL) & 1UL) == 0UL) {
        setPixel(screenBuf, 0, 0, true);
        setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
      }
    }

    flushGamePanels();
  }

  // Clean restart transition without any thick full-height column sweep
  void renderRestart(byte *screenBuf,
                     unsigned long elapsedMs,
                     unsigned long totalMs,
                     int paddleDrawX = -1,
                     int paddleY = GAME_HEIGHT - 1,
                     int paddleWidth = 0) const {
    clearArea(screenBuf);
    if (totalMs < 1UL) totalMs = 1UL;
    if (paddleDrawX >= 0 && paddleWidth > 0 && ((elapsedMs / 90UL) & 1UL) == 0UL) {
      drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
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
  QLearningAgent     rlAgent;
  MetaQLearningAgent metaAgent;
  GameRenderer       renderer;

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

  // Build checksummed snapshot of Q-table + FULL autonomous AI state
  void exportSaveData(RLSaveData &out, bool gameModeCurrentlyOn) const {
    memset(&out, 0, sizeof(out));
    out.magic            = RL_SAVE_MAGIC;
    out.version          = RL_SAVE_VERSION;
    out.qCount           = (uint16_t)RL_TOTAL_Q;
    out.gameModeOn       = gameModeCurrentlyOn ? 1 : 0;
    out.aiMode           = (uint8_t)aiMode;
    out.activeBalls      = (uint8_t)activeBalls;
    out.consecutiveWins  = (uint8_t)(consecutiveWins > 255 ? 255 : (consecutiveWins < 0 ? 0 : consecutiveWins));
    out.level            = level;
    out.targetCatches    = targetCatches;
    out.highScore        = highScore;
    out.levelSpeed       = levelSpeed;

    out.paddleWidth      = (uint8_t)config.paddleWidth;
    out.reboundBlendPct  = (uint8_t)(int)roundf(aiReboundBlend * 100.0f);
    out.steeringAuthPct  = (uint8_t)(int)roundf(aiSteeringAuthority * 100.0f);
    out.decisionMs       = (uint8_t)((aiDecisionIntervalMs < 12UL) ? 12UL : ((aiDecisionIntervalMs > 80UL) ? 80UL : aiDecisionIntervalMs));
    out.gravity          = config.gravity;
    out.paddleMoveSpeed  = config.paddleMoveSpeed;
    out.alpha            = rlAgent.alpha;
    out.gamma            = rlAgent.gamma;
    out.minEpsilon       = rlAgent.minEpsilon;
    out.decayFactor      = rlAgent.decayFactor;
    out.initVelX         = config.initVelX;
    out.maxVelX          = config.maxVelX;
    out.initVelY         = config.initVelY;
    out.minBounceVelY    = config.minBounceVelY;
    out.maxBounceVelY    = config.maxBounceVelY;
    out.wallDamping      = config.wallDamping;
    out.randomVariation  = config.randomVariation;
    out.speedScalePerHit = config.speedScalePerHit;

    out.stagePlaySec     = (uint32_t)stagePlaySec;
    out.stageEpisodes    = stageEpisodes;
    out.maxAchievedSpeed = maxAchievedSpeed;
    out.best5BallSpeed   = best5BallSpeed;
    out.bestFitness      = bestFitness;

    out.episodes         = rlAgent.episodes;
    out.wins             = rlAgent.wins;
    out.totalCatches     = rlAgent.totalCatches;
    out.epsilon          = rlAgent.epsilon;
    out.avgReward        = rlAgent.avgReward;
    out.lastEpReward     = rlAgent.lastEpReward;
    rlAgent.exportQTable(out.qTable);
    rlAgent.exportVisits(out.visitCount);
    metaAgent.exportQ(out.metaQTable);
    metaAgent.exportVisits(out.metaVisits);
    out.metaDecisions    = metaAgent.decisions;
    out.metaEpsilon      = metaAgent.epsilon;
    out.metaAvgReward    = metaAgent.avgReward;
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

    level = (in.level >= 1 && in.level <= 999999) ? in.level : 1;
    activeBalls = (in.activeBalls >= 1 && in.activeBalls <= GAME_MAX_BALLS) ? in.activeBalls : 1;
    consecutiveWins = in.consecutiveWins;
    targetCatches = (in.targetCatches >= 4 && in.targetCatches <= 9999) ? in.targetCatches : 8;
    levelSpeed = (isfinite(in.levelSpeed) && in.levelSpeed >= config.minSpeedScale && in.levelSpeed <= config.maxSpeedScale)
                   ? in.levelSpeed : 1.0f;

    setPaddleWidthSafe((in.paddleWidth >= 1 && in.paddleWidth <= (GAME_WIDTH - 1)) ? in.paddleWidth : recommendedTrayWidth(activeBalls));
    ensureBalancedTray();
    setGravitySafe((isfinite(in.gravity) && in.gravity >= 2.0f && in.gravity <= 60.0f) ? in.gravity : 10.5f);
    config.paddleMoveSpeed = (isfinite(in.paddleMoveSpeed) && in.paddleMoveSpeed >= 2.0f && in.paddleMoveSpeed <= 200.0f)
                               ? in.paddleMoveSpeed : 13.0f;
    aiReboundBlend       = clampF((float)in.reboundBlendPct / 100.0f, 0.0f, 1.0f);
    aiSteeringAuthority  = clampF((float)in.steeringAuthPct / 100.0f, 0.0f, 1.0f);
    aiDecisionIntervalMs = (in.decisionMs >= 12 && in.decisionMs <= 80) ? (unsigned long)in.decisionMs : RL_DECISION_INTERVAL_MS;

    rlAgent.alpha       = (isfinite(in.alpha) && in.alpha >= 0.01f && in.alpha <= 0.60f) ? in.alpha : 0.14f;
    rlAgent.gamma       = (isfinite(in.gamma) && in.gamma >= 0.50f && in.gamma <= 0.99f) ? in.gamma : 0.95f;
    rlAgent.minEpsilon  = (isfinite(in.minEpsilon) && in.minEpsilon >= 0.01f && in.minEpsilon <= 0.30f) ? in.minEpsilon : 0.03f;
    rlAgent.decayFactor = (isfinite(in.decayFactor) && in.decayFactor >= 0.90f && in.decayFactor <= 0.999f) ? in.decayFactor : 0.985f;

    if (isfinite(in.initVelX) && in.initVelX >= 1.5f && in.initVelX <= 15.0f) config.initVelX = in.initVelX;
    if (isfinite(in.maxVelX)  && in.maxVelX  >= 3.0f && in.maxVelX  <= 25.0f) config.maxVelX  = in.maxVelX;
    if (isfinite(in.initVelY) && in.initVelY <= -5.0f && in.initVelY >= -20.0f) config.initVelY = in.initVelY;
    if (isfinite(in.minBounceVelY) && in.minBounceVelY >= 5.0f && in.minBounceVelY <= 20.0f) config.minBounceVelY = in.minBounceVelY;
    if (isfinite(in.maxBounceVelY) && in.maxBounceVelY >= config.minBounceVelY && in.maxBounceVelY <= 22.0f) config.maxBounceVelY = in.maxBounceVelY;
    if (isfinite(in.wallDamping) && in.wallDamping >= 0.85f && in.wallDamping <= 1.00f) config.wallDamping = in.wallDamping;
    if (isfinite(in.randomVariation) && in.randomVariation >= 0.0f && in.randomVariation <= 0.80f) config.randomVariation = in.randomVariation;
    if (isfinite(in.speedScalePerHit) && in.speedScalePerHit >= 0.0f && in.speedScalePerHit <= 0.15f) config.speedScalePerHit = in.speedScalePerHit;

    stagePlaySec     = (float)in.stagePlaySec;
    stageEpisodes    = in.stageEpisodes;
    maxAchievedSpeed = (isfinite(in.maxAchievedSpeed) && in.maxAchievedSpeed >= 0.25f) ? in.maxAchievedSpeed : levelSpeed;
    best5BallSpeed   = (isfinite(in.best5BallSpeed) && in.best5BallSpeed >= 0.0f) ? in.best5BallSpeed : 0.0f;
    bestFitness      = isfinite(in.bestFitness) ? in.bestFitness : 0.0f;
    currentFitness   = computeMetaFitness(0.0f, 0.0f);

    if (in.highScore > highScore && in.highScore <= 9999) {
      highScore = in.highScore;
    }

    rlAgent.episodes     = (in.episodes >= 0) ? in.episodes : 0;
    rlAgent.wins         = (in.wins >= 0) ? in.wins : 0;
    rlAgent.totalCatches = (in.totalCatches >= 0) ? in.totalCatches : 0;
    rlAgent.epsilon      = (isfinite(in.epsilon) && in.epsilon >= rlAgent.minEpsilon && in.epsilon <= 1.0f)
                             ? in.epsilon : 0.70f;
    rlAgent.avgReward    = isfinite(in.avgReward) ? in.avgReward : 0.0f;
    rlAgent.lastEpReward = isfinite(in.lastEpReward) ? in.lastEpReward : 0.0f;
    rlAgent.importQTable(in.qTable);
    rlAgent.importVisits(in.visitCount);
    rlAgent.resetEpisode();

    metaAgent.importQ(in.metaQTable);
    metaAgent.importVisits(in.metaVisits);
    metaAgent.decisions = (in.metaDecisions >= 0) ? in.metaDecisions : 0;
    metaAgent.epsilon   = (isfinite(in.metaEpsilon) && in.metaEpsilon >= metaAgent.minEpsilon && in.metaEpsilon <= 1.0f)
                            ? in.metaEpsilon : 0.90f;
    metaAgent.avgReward = isfinite(in.metaAvgReward) ? in.metaAvgReward : 0.0f;
    metaAgent.hasPrev   = false;
    metaWindowCount     = 0;
    metaWindowWins      = 0;
    metaWindowRatioSum  = 0.0f;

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

  // Time limits & forced episode gates COMPLETELY REMOVED!
  // Kept strictly as zero-returning stubs for NTP_clock_2.0.ino JSON compatibility.
  // AI decides progression freely to achieve 5-ball balancing at MAXIMUM speed.
  uint32_t getRequiredStageSec(int ballsCount) const {
    (void)ballsCount;
    return 0UL; // No time limit!
  }

  uint32_t getRequiredStageEpisodes(int ballsCount) const {
    (void)ballsCount;
    return 0UL; // No forced episode count limit!
  }

  float getRequiredWinRate(int ballsCount) const {
    (void)ballsCount;
    return 0.0f; // Managed autonomously by Meta-AI!
  }

  int minBalancedTrayWidth(int ballsCount) const {
    if (ballsCount <= 1) return 1;
    if (ballsCount == 2) return 3;
    if (ballsCount == 3) return 4;
    if (ballsCount == 4) return 6;
    return 7; // 5 balls -> min 7 LEDs
  }

  int recommendedTrayWidth(int ballsCount) const {
    if (ballsCount == 1) return 3;
    if (ballsCount == 2) return 4;
    if (ballsCount == 3) return 5;
    if (ballsCount == 4) return 7;
    return 8; // 5 balls -> 8 LEDs
  }

  int maxBalancedTrayWidth(int ballsCount) const {
    if (ballsCount == 1) return 3;
    if (ballsCount == 2) return 4;
    if (ballsCount == 3) return 5;
    if (ballsCount == 4) return 8;
    return 9; // 5 balls -> max 9 LEDs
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
    GameConfig defaults;
    config.initVelX         = defaults.initVelX;
    config.maxVelX          = defaults.maxVelX;
    config.initVelY         = defaults.initVelY;
    config.minBounceVelY    = defaults.minBounceVelY;
    config.maxBounceVelY    = defaults.maxBounceVelY;
    config.wallDamping      = defaults.wallDamping;
    config.randomVariation  = defaults.randomVariation;
    config.speedScalePerHit = defaults.speedScalePerHit;
    config.paddleMoveSpeed  = defaults.paddleMoveSpeed;

    level = 1;
    activeBalls = 1;
    levelSpeed = 1.0f;
    targetCatches = 8;
    consecutiveWins = 0;
    consecutiveLosses = 0;
    winsToLevelUp = 1;
    lastLevelUpMs = 0;
    stagePlaySec = 0.0f;
    stageEpisodes = 0;
    episodesAtConfig = 0;
    bestRatioInConfig = 0.0f;
    episodesSinceWin = 0;
    recoverStep = 0;
    maxAchievedSpeed = 1.0f;
    best5BallSpeed = 0.0f;
    lastWinSpeed = 1.0f;
    lastWinGravity = defaults.gravity;
    lastWinInitVelX = defaults.initVelX;
    lastWinTrayW = recommendedTrayWidth(1);
    currentFitness = 0.0f;
    bestFitness = 0.0f;

    aiDecisionIntervalMs = RL_DECISION_INTERVAL_MS;
    aiReboundBlend       = 0.0f; // 0% predictive cheat in pure RL mode!
    aiSteeringAuthority  = 0.0f; // 0% predictive steering in pure RL mode!
    currentTrayGear      = 1.0f;
    upLeverStep          = 0;
    metaWindowCount      = 0;
    metaWindowWins       = 0;
    metaWindowRatioSum   = 0.0f;
    lastMetaAction       = 0;
    lastInvalidMetaPenalty = 0.0f;

    setPaddleWidthSafe(recommendedTrayWidth(1));
    setGravitySafe(defaults.gravity);
    rlAgent.alpha       = 0.16f;
    rlAgent.gamma       = 0.95f;
    rlAgent.minEpsilon  = 0.04f;
    rlAgent.decayFactor = 0.995f;
    metaAgent.reset();
    resetPerfWindow();
    aiDecision = "PURE RL";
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

  // Fast headless training burst using FULL autonomous AI control (no time limits!)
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
      float simDt = (levelSpeed > 4.0f) ? 0.01f : 0.02f;
      int decisionEvery = (int)roundf(((float)aiDecisionIntervalMs / 1000.0f) / simDt);
      if (decisionEvery < 1) decisionEvery = 1;
      if (decisionEvery > 6) decisionEvery = 6;
      int stepsRun = 0;

      for (int step = 0; step < 3000; step++) {
        stepsRun = step + 1;
        // PURE observable urgency ONLY (NO estimateTimeToPaddle physics solver!)
        int urgentIdx = selectUrgentBallRaw(simBalls, activeBalls, simPaddle.getCenterX());
        const BallPhysics &ub = simBalls[urgentIdx];

        if ((step % decisionEvery) == 0) {
          // PURE raw observable state ONLY (NO predictLandingX / multi-ball lookahead cheat!)
          float relDx = ub.ballX - simPaddle.getCenterX();
          int curState = rlAgent.encodeState(simPaddle.getCenterX(), ub.ballX, ub.ballY,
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

        // 100% PURE Q-Learning action: LEFT / STAY / RIGHT ONLY (NO moveToward / gear / blend!)
        applyActionToPaddle(simPaddle, rlAction, simDt, levelSpeed);

        int hitCount = 0;
        bool anyMiss = false;
        for (int b = 0; b < activeBalls; b++) {
          bool hp = false, hw = false, miss = false;
          simBalls[b].update(simDt, config, simPaddle.paddleX, levelSpeed, epScore, hp, hw, miss);
          if (hp) hitCount++;
          if (miss) anyMiss = true;
        }

        if (hitCount > 0) {
          epScore += hitCount;
          rlAgent.totalCatches += hitCount;
          if (epScore > highScore) {
            highScore = epScore;
            highScoreDirty = true;
          }
          if (rlAgent.hasPrev) {
            int postIdx = selectUrgentBallRaw(simBalls, activeBalls, simPaddle.getCenterX());
            const BallPhysics &pb = simBalls[postIdx];
            int ns = rlAgent.encodeState(simPaddle.getCenterX(), pb.ballX, pb.ballY,
                                         pb.velocityX, pb.velocityY);
            rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, 10.0f * (float)hitCount, ns, false);
            rlAgent.prevAbsDx = fabsf(pb.ballX - simPaddle.getCenterX());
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

      stagePlaySec += (float)stepsRun * simDt;
      if (!lost && !won && epScore >= targetCatches) won = true;
      onEpisodeFinished(won, epScore);

#if defined(ESP32)
      if ((ep % 5) == 4) yield();
#endif
    }

    // Re-sync live game state cleanly after turbo training burst
    aiMode = savedMode;
    markSaveDirty(true);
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
        if (aiMode == AI_RL) {
          stagePlaySec += dt; // Advance real wall-clock training timer!
        }
        int hitCount = 0;
        bool anyMiss = false;

        for (int b = 0; b < activeBalls; b++) {
          bool hitPaddle = false;
          bool hitWall = false;
          bool missedBottom = false;

          balls[b].update(dt, config, paddle.paddleX, levelSpeed, score,
                          hitPaddle, hitWall, missedBottom);

          if (hitPaddle) hitCount++;
          if (missedBottom) anyMiss = true;
        }

        if (hitCount > 0) {
          score += hitCount;
          lastScore = score;
          lastHitAnimMs = nowMs;
          pickNextAiAimOffset();
          if (aiMode == AI_RL) {
            rlAgent.totalCatches += hitCount;
            if (rlAgent.hasPrev) {
              int postIdx = selectUrgentBallRaw(balls, activeBalls, paddle.getCenterX());
              const BallPhysics &pb = balls[postIdx];
              int ns = rlAgent.encodeState(paddle.getCenterX(), pb.ballX, pb.ballY,
                                           pb.velocityX, pb.velocityY);
              rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, 10.0f * (float)hitCount, ns, false);
              rlAgent.prevAbsDx = fabsf(pb.ballX - paddle.getCenterX());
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
            break; // Never also process a simultaneous miss after winning the round!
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
    float pSpeedScale = (levelSpeed > 1.0f) ? (1.0f + (levelSpeed - 1.0f) * 0.90f) : (0.90f + 0.10f * levelSpeed);
    float effTraySpeed = config.paddleMoveSpeed * pSpeedScale * currentTrayGear;
    const char *actionLabel = (currentRlAction == 0) ? "LEFT" : ((currentRlAction == 2) ? "RIGHT" : "STAY");

    String json;
    json.reserve(960);
    json += "{";
    json += "\"enabled\":" + String(isEnabled() ? "true" : "false") + ",";
    json += "\"autoPlay\":" + String(autoPlay ? "true" : "false") + ",";
    json += "\"fullAI\":true,";
    json += "\"pureRL\":true,";
    json += "\"timeLimit\":false,";
    json += "\"goal5Balls\":" + String(activeBalls >= GAME_MAX_BALLS ? "true" : "false") + ",";
    json += "\"aiMode\":\"" + String(gameAIModeToString(aiMode)) + "\",";
    json += "\"buckets\":" + String(bucketsEnabled ? "true" : "false") + ",";
    json += "\"state\":\"" + String(gameStateToString(state)) + "\",";
    json += "\"countdown\":" + String(countdownActive ? "true" : "false") + ",";
    json += "\"score\":" + String(score) + ",";
    json += "\"lastScore\":" + String(lastScore) + ",";
    json += "\"target\":" + String(targetCatches) + ",";
    json += "\"best\":" + String(highScore) + ",";
    json += "\"level\":" + String(level) + ",";
    json += "\"balls\":" + String(activeBalls) + ",";
    json += "\"winsReq\":" + String(winsToLevelUp) + ",";
    json += "\"winStreak\":" + String(consecutiveWins) + ",";
    json += "\"speed\":" + String(levelSpeed, 2) + ",";
    json += "\"maxSpeed\":" + String(maxAchievedSpeed, 2) + ",";
    json += "\"best5Spd\":" + String(best5BallSpeed, 2) + ",";
    json += "\"fitness\":" + String(currentFitness, 1) + ",";
    json += "\"gravity\":" + String(config.gravity, 1) + ",";
    json += "\"baseSpeed\":" + String(config.initVelX, 1) + ",";
    json += "\"initVy\":" + String(config.initVelY, 1) + ",";
    json += "\"wallDamp\":" + String(config.wallDamping, 3) + ",";
    json += "\"randVar\":" + String(config.randomVariation, 2) + ",";
    json += "\"spdPerHit\":" + String(config.speedScalePerHit, 3) + ",";
    json += "\"paddleSpeed\":" + String(config.paddleMoveSpeed, 1) + ",";
    json += "\"trayGear\":" + String(currentTrayGear, 2) + ",";
    json += "\"trayEffSpd\":" + String(effTraySpeed, 1) + ",";
    json += "\"trayAction\":\"" + String(actionLabel) + "\",";
    json += "\"urgentBall\":" + String(lastUrgentIdx + 1) + ",";
    json += "\"reboundBlend\":" + String(lastReboundBlendPct) + ",";
    json += "\"authority\":" + String((int)roundf(aiSteeringAuthority * 100.0f)) + ",";
    json += "\"decisionMs\":" + String((int)aiDecisionIntervalMs) + ",";
    json += "\"paddleW\":" + String(config.paddleWidth) + ",";
    json += "\"minTrayW\":" + String(minBalancedTrayWidth(activeBalls)) + ",";
    json += "\"maxTrayW\":" + String(maxBalancedTrayWidth(activeBalls)) + ",";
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
    json += "\"coverage\":" + String(rlAgent.getCoveragePercent()) + ",";
    json += "\"uniformity\":" + String(rlAgent.getUniformityPercent()) + ",";
    json += "\"metaEp\":" + String(metaAgent.decisions) + ",";
    json += "\"metaEps\":" + String(metaAgent.epsilon, 3) + ",";
    json += "\"metaCov\":" + String(metaAgent.getCoveragePercent()) + ",";
    json += "\"metaAvgR\":" + String(metaAgent.avgReward, 1) + ",";
    json += "\"metaAct\":\"" + String(MetaQLearningAgent::actionName(lastMetaAction)) + "\",";
    json += "\"stagnation\":" + String(episodesSinceWin) + ",";
    json += "\"trayTight\":" + String(getTrayTightnessPct()) + ",";
    json += "\"avgR\":" + String(rlAgent.avgReward, 1) + ",";
    json += "\"lastEpR\":" + String(rlAgent.lastEpReward, 1) + ",";
    json += "\"aiDecision\":\"" + String(aiDecision) + "\",";
    json += "\"stageSec\":" + String((int)stagePlaySec) + ",";
    json += "\"stageReqSec\":0,";
    json += "\"stageEp\":" + String((int)stageEpisodes) + ",";
    json += "\"stageReqEp\":0,";
    json += "\"stageReqWr\":0,";
    json += "\"saveBytes\":" + String((int)sizeof(RLSaveData)) + ",";
    json += "\"saved\":" + String(restoredFromFlash ? "true" : "false");
    json += "}";
    return json;
  }

private:
  GameState  state = CLOCK_MODE;
  GameAIMode aiMode = AI_RL;
  bool       autoPlay = true;

  // Curriculum progression (NO time limits; FULL autonomous AI control)
  int      level             = 1;
  int      activeBalls       = 1;
  float    levelSpeed        = 1.0f;
  int      targetCatches     = 8;
  int      consecutiveWins   = 0;
  int      consecutiveLosses = 0;
  int      winsToLevelUp     = 1;
  float    stagePlaySec      = 0.0f; // Telemetry only (NOT a limit!)
  uint32_t stageEpisodes     = 0;    // Telemetry only (NOT a limit!)

  // Meta-AI control parameters (ALL freely tuned by the AI to reach 5 balls @ max speed!)
  unsigned long aiDecisionIntervalMs = RL_DECISION_INTERVAL_MS; // 12..80ms reaction cadence (Meta-RL tuned)
  float         aiReboundBlend       = 0.0f;                    // 0% predictive lookahead in pure RL
  float         aiSteeringAuthority  = 0.0f;                    // 0% predictive steering in pure RL
  float         maxAchievedSpeed     = 1.0f;                    // Record sustainable speed
  float         best5BallSpeed       = 0.0f;                    // Record sustainable 5-ball speed
  float         currentFitness       = 0.0f;
  float         bestFitness          = 0.0f;
  int           episodesAtConfig     = 0;
  float         bestRatioInConfig    = 0.0f;
  int           episodesSinceWin     = 0;
  int           recoverStep          = 0;
  float         lastWinSpeed         = 1.0f;
  float         lastWinGravity       = 10.5f;
  float         lastWinInitVelX      = 4.2f;
  int           lastWinTrayW         = 3;

  // Meta-RL decision window state (NO hardcoded curriculum!)
  int           metaWindowCount        = 0;
  int           metaWindowWins         = 0;
  float         metaWindowRatioSum     = 0.0f;
  int           lastMetaAction         = 0;
  float         lastInvalidMetaPenalty = 0.0f;

  int getTrayTightnessPct() const {
    int minW = minBalancedTrayWidth(activeBalls);
    int maxW = maxBalancedTrayWidth(activeBalls);
    int span = maxW - minW;
    if (span <= 0) return 100;
    int tight = ((maxW - config.paddleWidth) * 100) / span;
    if (tight < 0) tight = 0;
    if (tight > 100) tight = 100;
    return tight;
  }

  // Sliding performance window so the AI decides optimal speed, balls, tray & physics
  uint8_t     recentWins[RL_WINDOW_SIZE]   = {0};
  float       recentRatios[RL_WINDOW_SIZE] = {0.0f};
  int         perfCount                    = 0;
  int         perfIndex                    = 0;
  const char *aiDecision                   = "CLIMB->5B";

  int   currentRlAction     = 1;
  int   lastUrgentIdx       = 0;
  int   lastReboundBlendPct = 0;
  int   upLeverStep         = 0; // Rotates speed / physics / tray / RL refinements at 5 balls
  float currentTrayGear     = 1.0f; // Continuous AI tray speed multiplier
  float aiAimOffset         = 0.0f;
  float aiTargetX           = 6.5f;

  static float clampF(float v, float lo, float hi) {
    if (!isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
  }

  // Objective function driving the AI:
  //   #1 priority: 5 balls balancing
  //   #2 priority: MAXIMUM sustainable speed
  //   #3 priority: tight balanced tray & high catch reliability
  float computeObjectiveFitness(float winRate, float avgRatio) const {
    return (float)activeBalls * 120.0f
         + levelSpeed * 45.0f
         + (config.gravity / 10.5f) * 8.0f
         + avgRatio * 35.0f
         + winRate * 25.0f
         + (float)(GAME_WIDTH - config.paddleWidth) * 2.0f;
  }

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
    (void)baseCenterX; // Fully randomized spawn positions (no fixed memorizable start!)
    for (int i = 0; i < GAME_MAX_BALLS; i++) arr[i].active = false;
    if (count < 1) count = 1;
    if (count > GAME_MAX_BALLS) count = GAME_MAX_BALLS;

    const float minX = 1.0f;
    const float maxX = (float)(config.arenaWidth - 2);
    const float minY = 0.8f;
    const float maxY = (float)config.paddleY - 2.2f; // Rows 0.8..4.8: fair reaction height
    const float gScale = clampF(sqrtf(fmaxf(2.0f, config.gravity) / 10.5f), 0.50f, 2.50f);

    for (int i = 0; i < count; i++) {
      float startX = minX;
      float startY = minY;
      // Pick random (x, y); retry a few times to avoid spawning directly on top of another ball
      for (int attempt = 0; attempt < 8; attempt++) {
        startX = minX + ((float)random(0, 1001) / 1000.0f) * (maxX - minX);
        startY = minY + ((float)random(0, 1001) / 1000.0f) * (maxY - minY);
        bool overlap = false;
        for (int j = 0; j < i; j++) {
          float dx = startX - arr[j].ballX;
          float dy = startY - arr[j].ballY;
          if ((dx * dx + dy * dy) < 1.2f) { overlap = true; break; }
        }
        if (!overlap) break;
      }

      float dir = (random(0, 2) == 0) ? -1.0f : 1.0f;
      arr[i].reset(config, startX, startY, spdMult, dir);

      // Randomize horizontal speed multiplier (0.80..1.20x) & vertical arc velocity
      float vxMult = 0.80f + ((float)random(0, 401) / 1000.0f);
      arr[i].velocityX *= vxMult;
      float maxScaledVx = config.maxVelX * arr[i].speedScale;
      arr[i].velocityX = clampF(arr[i].velocityX, -maxScaledVx, maxScaledVx);

      float randVy = -11.0f + ((float)random(0, 1351) / 100.0f); // -11.0..+2.5 rows/s
      arr[i].velocityY = randVy * arr[i].speedScale * gScale;
    }
  }

  void spawnAllActiveBalls() {
    spawnBallsInto(balls, activeBalls, levelSpeed, paddle.getCenterX());
  }

  // PURE observable urgency selector (ZERO physics simulation, ZERO landing-X prediction!)
  // Falling balls have priority over rising balls; closer to paddle row (higher Y) comes first.
  int selectUrgentBallRaw(const BallPhysics *arr, int count, float paddleCenterX) const {
    int bestIdx = 0;
    float bestRisk = 9999.0f;
    for (int i = 0; i < count; i++) {
      if (!arr[i].active) continue;
      float fallingBias = (arr[i].velocityY >= 0.0f) ? 0.0f : 12.0f;
      float distY = (float)config.paddleY - arr[i].ballY;
      if (distY < 0.0f) distY = 0.0f;
      float tieX = fabsf(arr[i].ballX - paddleCenterX) * 0.04f;
      float risk = fallingBias + distY + tieX;
      if (risk < bestRisk) {
        bestRisk = risk;
        bestIdx = i;
      }
    }
    return bestIdx;
  }

  // Pick most urgent ball using time-to-impact + horizontal distance tie-break (AI_SMART showcase ONLY)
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

  float computeStepReward(float oldAbsDx, float newAbsDx, float ballY) const {
    float r = 0.0f;
    if (newAbsDx <= 0.85f) {
      r += (ballY >= 4.5f) ? 0.45f : 0.25f; // Aligned under ball (bonus near bottom!)
    } else if (newAbsDx < oldAbsDx - 0.05f) {
      r += 0.35f; // Moved closer to urgent target
    } else if (newAbsDx > oldAbsDx + 0.05f) {
      r -= 0.30f; // Moved away from urgent target
    } else {
      r -= 0.05f;
    }
    return r;
  }

  // Pure RL action execution: moves LEFT / STAY / RIGHT smoothly with NO target-setpoint clamp
  void applyActionToPaddle(PaddleController &p, int action, float dt, float spdMult) {
    float pSpeedScale = (spdMult > 1.0f) ? (1.0f + (spdMult - 1.0f) * 0.90f) : (0.90f + 0.10f * spdMult);
    if (action == 0)      p.moveLeft(dt, config, pSpeedScale);
    else if (action == 2) p.moveRight(dt, config, pSpeedScale);
  }

  // Non-hackable objective score for Meta-RL (rewards balls & speed ONLY when actually catching!)
  float computeMetaFitness(float avgRatio, float winRate) const {
    float perf = clampF(avgRatio, 0.0f, 1.0f);
    float tightBonus = (float)getTrayTightnessPct() * 0.40f;
    return ((float)activeBalls * 120.0f + levelSpeed * 60.0f + tightBonus) * perf
         + winRate * 110.0f;
  }

  // Execute a Meta-RL action (ONLY limits enforced: 1..5 balls & balanced tray width!)
  // Returns negative penalty if the chosen action hits a hard limit.
  float executeMetaAction(int action) {
    float penalty = 0.0f;
    int minW = minBalancedTrayWidth(activeBalls);
    int maxW = maxBalancedTrayWidth(activeBalls);

    switch (action) {
      case 0: // HOLD: train current config longer
        break;
      case 1: // BALL +1
        if (activeBalls < GAME_MAX_BALLS) {
          activeBalls++;
          stagePlaySec = 0.0f;
          stageEpisodes = 0;
          ensureBalancedTray();
          targetCatches = 10 + activeBalls * 2;
          rlAgent.boostExploration(0.20f);
          saveForceNow = true;
        } else {
          penalty = -1.5f;
        }
        break;
      case 2: // BALL -1
        if (activeBalls > 1) {
          activeBalls--;
          ensureBalancedTray();
          targetCatches = 10 + activeBalls * 2;
        } else {
          penalty = -1.5f;
        }
        break;
      case 3: // SPEED UP (no 2x cap!)
        if (levelSpeed < config.maxSpeedScale - 0.01f) {
          levelSpeed = clampF(levelSpeed * 1.10f, config.minSpeedScale, config.maxSpeedScale);
        } else {
          penalty = -1.0f;
        }
        break;
      case 4: // SPEED DN
        if (levelSpeed > 0.55f) {
          levelSpeed = clampF(levelSpeed * 0.90f, 0.50f, config.maxSpeedScale);
        } else {
          penalty = -1.0f;
        }
        break;
      case 5: // TRAY -1 (within balanced bounds)
        if (config.paddleWidth > minW) {
          setPaddleWidthSafe(config.paddleWidth - 1);
        } else {
          penalty = -1.5f;
        }
        break;
      case 6: // TRAY +1 (within balanced bounds)
        if (config.paddleWidth < maxW) {
          setPaddleWidthSafe(config.paddleWidth + 1);
        } else {
          penalty = -1.5f;
        }
        break;
      case 7: // GRAV UP
        if (config.gravity < 36.0f) {
          setGravitySafe(clampF(config.gravity * 1.10f, 4.0f, 38.0f));
        } else {
          penalty = -1.0f;
        }
        break;
      case 8: // GRAV DN
        if (config.gravity > 5.5f) {
          setGravitySafe(clampF(config.gravity * 0.90f, 5.0f, 38.0f));
        } else {
          penalty = -1.0f;
        }
        break;
      case 9: // TRAY SPD+
        if (config.paddleMoveSpeed < 199.0f) {
          config.paddleMoveSpeed = clampF(config.paddleMoveSpeed * 1.18f + 1.5f, 6.0f, 200.0f);
        } else {
          penalty = -1.0f;
        }
        break;
      case 10: // TRAY SPD-
        if (config.paddleMoveSpeed > 7.0f) {
          config.paddleMoveSpeed = clampF(config.paddleMoveSpeed * 0.88f, 6.0f, 200.0f);
        } else {
          penalty = -1.0f;
        }
        break;
      case 11: // VX/ARC+
        config.initVelX        = clampF(config.initVelX * 1.05f, 2.2f, 10.0f);
        config.maxVelX         = clampF(config.initVelX * 2.15f, 5.0f, 22.0f);
        config.minBounceVelY   = clampF(config.minBounceVelY + 0.25f, 8.0f, 16.0f);
        config.maxBounceVelY   = clampF(config.maxBounceVelY + 0.25f, config.minBounceVelY + 0.5f, 18.0f);
        config.wallDamping     = clampF(config.wallDamping + 0.003f, 0.88f, 1.00f);
        config.randomVariation = clampF(config.randomVariation * 0.88f, 0.05f, 0.65f);
        break;
      case 12: // VX/ARC-
        config.initVelX         = clampF(config.initVelX * 0.94f, 2.2f, 10.0f);
        config.maxVelX          = clampF(config.initVelX * 2.15f, 5.0f, 22.0f);
        config.speedScalePerHit = clampF(config.speedScalePerHit * 0.85f, 0.003f, 0.06f);
        config.minBounceVelY    = clampF(config.minBounceVelY - 0.25f, 8.0f, 16.0f);
        config.maxBounceVelY    = clampF(config.maxBounceVelY - 0.25f, config.minBounceVelY + 0.5f, 18.0f);
        break;
      case 13: // RL TUNE (Agent 1 cadence, alpha, gamma, epsilon)
        if (aiDecisionIntervalMs > 12UL) {
          aiDecisionIntervalMs = (aiDecisionIntervalMs > 16UL) ? (aiDecisionIntervalMs - 4UL) : 12UL;
        }
        rlAgent.alpha = clampF(0.08f + ((float)random(0, 14) / 100.0f), 0.05f, 0.30f);
        rlAgent.gamma = clampF(0.90f + ((float)random(0, 10) / 100.0f), 0.88f, 0.99f);
        rlAgent.boostExploration(0.14f);
        break;
      default:
        break;
    }

    lastMetaAction = action;
    aiDecision = MetaQLearningAgent::actionName(action);
    return penalty;
  }

  // 100% PURE DUAL Q-LEARNING EPISODE HOOK (NO hardcoded if/else curriculum, NO time limits!)
  void onEpisodeFinished(bool won, int epScore) {
    rlAgent.finishEpisode(won);
    stageEpisodes++;
    episodesAtConfig++;
    episodesSinceSave++;
    saveDirty = true;

    float ratio = (targetCatches > 0) ? ((float)epScore / (float)targetCatches) : 0.0f;
    if (ratio > 1.0f) ratio = 1.0f;
    if (ratio > bestRatioInConfig) bestRatioInConfig = ratio;

    recentWins[perfIndex] = won ? 1 : 0;
    recentRatios[perfIndex] = ratio;
    perfIndex = (perfIndex + 1) % RL_WINDOW_SIZE;
    if (perfCount < RL_WINDOW_SIZE) perfCount++;

    metaWindowCount++;
    if (won) metaWindowWins++;
    metaWindowRatioSum += ratio;

    if (won) {
      consecutiveWins++;
      consecutiveLosses = 0;
      episodesSinceWin = 0;
      lastWinSpeed    = levelSpeed;
      lastWinGravity  = config.gravity;
      lastWinInitVelX = config.initVelX;
      lastWinTrayW    = config.paddleWidth;
      if (levelSpeed > maxAchievedSpeed) maxAchievedSpeed = levelSpeed;
      if (activeBalls == GAME_MAX_BALLS && levelSpeed > best5BallSpeed) {
        best5BallSpeed = levelSpeed;
        saveForceNow = true;
      }
    } else {
      consecutiveWins = 0;
      consecutiveLosses++;
      episodesSinceWin++;
    }

    // Every META_WINDOW_EPS episodes, Agent 2 (Meta-RL Q-table) learns from reward & chooses next action!
    if (metaWindowCount < META_WINDOW_EPS) return;

    float winRate  = (float)metaWindowWins / (float)metaWindowCount;
    float avgRatio = metaWindowRatioSum / (float)metaWindowCount;
    metaWindowCount    = 0;
    metaWindowWins     = 0;
    metaWindowRatioSum = 0.0f;

    float curFitness = computeMetaFitness(avgRatio, winRate);
    currentFitness = curFitness;
    if (curFitness > bestFitness) bestFitness = curFitness;

    int curMetaState = metaAgent.encodeState(activeBalls, avgRatio, winRate, levelSpeed);
    if (metaAgent.hasPrev) {
      float delta = curFitness - metaAgent.prevFitness;
      float reward = delta * 0.12f + curFitness * 0.015f + lastInvalidMetaPenalty;
      reward = clampF(reward, -30.0f, 30.0f);
      metaAgent.learn(metaAgent.prevState, metaAgent.prevAction, reward, curMetaState);
    }

    int action = metaAgent.chooseAction(curMetaState);
    lastInvalidMetaPenalty = executeMetaAction(action);
    level++;

    metaAgent.hasPrev     = true;
    metaAgent.prevState   = curMetaState;
    metaAgent.prevAction  = action;
    metaAgent.prevFitness = curFitness;
  }

  // 100% PURE TABULAR Q-LEARNING PADDLE CONTROL:
  //   - Sees ONLY raw observable (ballX, ballY, vx, vy) of urgent ball
  //   - ZERO predictLandingX(), ZERO computeMultiBallFocusX()
  //   - ZERO moveToward(), ZERO tray gear, ZERO steering authority blend!
  void updatePaddleRL(float dt, unsigned long nowMs) {
    int urgentIdx = selectUrgentBallRaw(balls, activeBalls, paddle.getCenterX());
    lastUrgentIdx = urgentIdx;
    const BallPhysics &ub = balls[urgentIdx];
    lastReboundBlendPct = 0; // Honest 0% predictive lookahead!
    currentTrayGear = 1.0f;

    if (lastDecisionMs == 0 || (nowMs - lastDecisionMs >= aiDecisionIntervalMs)) {
      lastDecisionMs = nowMs;

      float relDx = ub.ballX - paddle.getCenterX();
      int curState = rlAgent.encodeState(paddle.getCenterX(), ub.ballX, ub.ballY,
                                         ub.velocityX, ub.velocityY);
      float curAbsDx = fabsf(relDx);

      if (rlAgent.hasPrev) {
        float reward = computeStepReward(rlAgent.prevAbsDx, curAbsDx, ub.ballY);
        rlAgent.learn(rlAgent.prevState, rlAgent.prevAction, reward, curState, false);
      }

      currentRlAction = rlAgent.chooseAction(curState, relDx);
      rlAgent.hasPrev = true;
      rlAgent.prevState = curState;
      rlAgent.prevAction = currentRlAction;
      rlAgent.prevAbsDx = curAbsDx;
    }

    applyActionToPaddle(paddle, currentRlAction, dt, levelSpeed);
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
                                nowMs - stateEnterMs, dig3x8, targetCatches);
        break;

      case GAME_RESTART:
        renderer.renderRestart(screenBuf, nowMs - stateEnterMs, config.restartAnimMs,
                               paddle.getDrawX(config), paddle.rowY, paddle.width);
        break;

      default:
        break;
    }
  }
};

#endif // GAME_H
