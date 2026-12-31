#ifndef GAME_H
#define GAME_H

#include <Arduino.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "score_display.h"
#if defined(ESP32)
#include <SPIFFS.h>
#endif

// =======================================================================
// Single-Header Physics-Based Ball Balancing Game (Panels 0..1, 16x8)
//   Panels 0..1 (cols 0..15):  16x8 Ball Balancing Game Arena (EXACTLY 2 panels)
//   Panels 2..7 (cols 16..63): Independent HH:MM:SS Digital Clock (6 panels)
//
// Features:
//   1. GameState, GameConfig & Pure Tri-Agent RL Mode (Smart AI & Manual removed)
//   2. BallPhysics (exact constant-gravity rigid-sphere physics with spin & friction)
//   3. Multi-Ball support (1 -> 2 -> 3 balls, NO time limits!)
//   4. PaddleController (balanced horizontal-only paddle)
//   5. GameInput (minimal start/restart trigger)
//   6. TinyNNAgent (Agent 1: 12->20->5 live Neural Net) + MetaQLearningAgent (Agent 2: arena)
//      + SpeedQLearningAgent (Agent 3: 20ms speed mult + 3-ep game/tray speed)
//   7. GameRenderer (isolated Panels 0..1 renderer via refreshPanelRange)
//   8. GameEngine (state machine + SPIFFS atomic persistence)
//      Motive: Balanced 1/2/3-ball mastery at playable speed (0.50x..2.50x)
//      Limits preserved: Ball count (1..3) & Tray size balance per ball count
// =======================================================================

#define GAME_PANEL_START    0
#define GAME_PANEL_COUNT    2
#define GAME_WIDTH          (GAME_PANEL_COUNT * 8) // 16 columns (x = 0..15)
#define GAME_HEIGHT         8                      // 8 rows     (y = 0..7)
#define GAME_CLOCK_START    2                      // Panel 2 (col 16..63, 48 cols)
#define GAME_CLOCK_END      7                      // Panel 7
#define GAME_MAX_BALLS      3                      // Strict 1..3 ball curriculum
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

// Agent 1: Compact on-device Tiny Neural Network (DQN-lite, ESP32-C3 friendly)
//   12 inputs (Ball 1/2/3 predicted landing X & TTL + tray pos/width) -> 20 tanh -> 5 catch offsets
//   Weights: 12*20 + 20 + 20*5 + 5 = 365 floats (~1.46 KB, SMALLER than old 486-float Q-table!)
//   RAM replay buffer: 192 transitions (~19.5 KB BSS, NOT persisted to SPIFFS)
#define RL_NUM_STATES     12
#define RL_NUM_ACTIONS    5
#define RL_TOTAL_Q        365
#define NN_IN_DIM         12
#define NN_HID_DIM        20
#define NN_OUT_DIM        5
#define NN_TOTAL_WEIGHTS  ((NN_IN_DIM * NN_HID_DIM) + NN_HID_DIM + (NN_HID_DIM * NN_OUT_DIM) + NN_OUT_DIM) // 365
#define NN_REPLAY_CAP     192

// Meta-RL Agent 2 state/action space (controls balls, tray width, gravity, arc & RL tuning)
//   State = ballCount(3) x perfTier(3) x speedTier(2) = 18 states
//   Actions = 10 non-overlapping control actions (0..9)
#define META_BALL_BINS    3
#define META_PERF_BINS    3
#define META_SPD_BINS     2
#define META_NUM_STATES   (META_BALL_BINS * META_PERF_BINS * META_SPD_BINS) // 18
#define META_NUM_ACTIONS  10
#define META_TOTAL_Q      (META_NUM_STATES * META_NUM_ACTIONS) // 180 floats (~0.7 KB)
#define META_WINDOW_EPS   5  // Meta-RL observes performance over 5 episodes per decision

// Speed-RL Agent 3 state/action space (dual-rate: 20ms speed mult + 3-ep macro)
//   Fast 20ms loop (speed mult / currentTrayGear):
//     State = absDx(4) x urgency(3) x speedMult(4) x levelSpeed(3) = 144 states
//     Actions = 5 precise mult actions (0..4): HOLD, -0.20, -0.05, +0.05, +0.20
#define SPEED_FAST_DX_BINS      4
#define SPEED_FAST_URG_BINS     3
#define SPEED_FAST_GEAR_BINS    4
#define SPEED_FAST_LVL_BINS     3
#define SPEED_FAST_NUM_STATES   (SPEED_FAST_DX_BINS * SPEED_FAST_URG_BINS * SPEED_FAST_GEAR_BINS * SPEED_FAST_LVL_BINS) // 144
#define SPEED_FAST_NUM_ACTIONS  5
#define SPEED_FAST_TOTAL_Q      (SPEED_FAST_NUM_STATES * SPEED_FAST_NUM_ACTIONS) // 720 floats (~2.8 KB)
#define SPEED_DECISION_INTERVAL_MS 20UL  // Real-time 20ms speed mult adjustment cadence

//   Macro 3-ep loop (game speed & base tray move speed):
//     State = levelSpeed(3) x speedMult(2) x perfTier(3) x traySpd(2) = 36 states
//     Actions = 5 macro actions (0..4): HOLD, GAME SPD+, GAME SPD-, TRAY SPD+, TRAY SPD-
#define SPEED_LVL_BINS     3
#define SPEED_GEAR_BINS    2
#define SPEED_PERF_BINS    3
#define SPEED_TRAY_BINS    2
#define SPEED_NUM_STATES   (SPEED_LVL_BINS * SPEED_GEAR_BINS * SPEED_PERF_BINS * SPEED_TRAY_BINS) // 36
#define SPEED_NUM_ACTIONS  5
#define SPEED_TOTAL_Q      (SPEED_NUM_STATES * SPEED_NUM_ACTIONS) // 180 floats (~0.7 KB)
#define SPEED_WINDOW_EPS   3  // Macro loop observes performance over 3 episodes per decision

#define RL_SAVE_FILE        "/rlgame.bin"
#define RL_SAVE_TMP_FILE    "/rlgame.tmp"
#define RL_SAVE_MAGIC       0x524C4731UL // "RLG1"
#define RL_SAVE_VERSION     12
#define RL_SAVE_VERSION_V11 11
#define RL_SAVE_INTERVAL_MS 90000UL      // Wear-safe 90s flash save interval on SPIFFS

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
  float    best3BallSpeed;
  float    bestFitness;

  int32_t  episodes;
  int32_t  wins;
  int32_t  totalCatches;
  float    epsilon;
  float    avgReward;
  float    lastEpReward;

  float    nnWeights[NN_TOTAL_WEIGHTS];  // Agent 1 live Neural Network weights (365 floats, 1.46 KB)
  int32_t  nnTrainSteps;                 // Agent 1 total mini-batch SGD updates
  float    metaQTable[META_TOTAL_Q];     // Meta-RL Q-table (Agent 2: balls/trayW/grav/arc/RL)
  uint8_t  metaVisits[META_TOTAL_Q];   // Saturating 0..255 visit count (Agent 2)
  int32_t  metaDecisions;
  float    metaEpsilon;
  float    metaAvgReward;
  float    trayGear;                         // Agent 3 learned speed mult (currentTrayGear)
  float    speedQTable[SPEED_TOTAL_Q];       // Agent 3 macro Q-table (game spd & tray spd)
  uint8_t  speedVisits[SPEED_TOTAL_Q];       // Agent 3 macro visit counts
  int32_t  speedDecisions;
  float    speedEpsilon;
  float    speedAvgReward;
  float    speedFastQTable[SPEED_FAST_TOTAL_Q]; // Agent 3 fast 20ms Q-table (speed mult)
  uint8_t  speedFastVisits[SPEED_FAST_TOTAL_Q]; // Agent 3 fast 20ms visit counts
  int32_t  speedFastDecisions;
  float    speedFastEpsilon;
  float    speedFastAvgReward;
  uint32_t ballEp[GAME_MAX_BALLS];        // Episodes played per 1/2/3 ball mode
  uint32_t ballWins[GAME_MAX_BALLS];      // Wins per 1/2/3 ball mode
  float    metaBallShare[GAME_MAX_BALLS]; // EMA ball-mode rotation share (1/2/3 balls)
  uint32_t checksum;
};

// Legacy V11 snapshot layout (for seamless V11 -> V12 migration without losing trained AI)
struct RLSaveDataV11 {
  uint32_t magic;
  uint16_t version;
  uint16_t qCount;

  uint8_t  gameModeOn;
  uint8_t  aiMode;
  uint8_t  activeBalls;
  uint8_t  consecutiveWins;
  int32_t  level;
  int32_t  targetCatches;
  int32_t  highScore;
  float    levelSpeed;

  uint8_t  paddleWidth;
  uint8_t  reboundBlendPct;
  uint8_t  steeringAuthPct;
  uint8_t  decisionMs;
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

  uint32_t stagePlaySec;
  uint32_t stageEpisodes;
  float    maxAchievedSpeed;
  float    best3BallSpeed;
  float    bestFitness;

  int32_t  episodes;
  int32_t  wins;
  int32_t  totalCatches;
  float    epsilon;
  float    avgReward;
  float    lastEpReward;

  float    nnWeights[NN_TOTAL_WEIGHTS];
  int32_t  nnTrainSteps;
  float    metaQTable[META_TOTAL_Q];
  uint8_t  metaVisits[META_TOTAL_Q];
  int32_t  metaDecisions;
  float    metaEpsilon;
  float    metaAvgReward;
  float    trayGear;
  float    speedQTable[SPEED_TOTAL_Q];
  uint8_t  speedVisits[SPEED_TOTAL_Q];
  int32_t  speedDecisions;
  float    speedEpsilon;
  float    speedAvgReward;
  float    speedFastQTable[SPEED_FAST_TOTAL_Q];
  uint8_t  speedFastVisits[SPEED_FAST_TOTAL_Q];
  int32_t  speedFastDecisions;
  float    speedFastEpsilon;
  float    speedFastAvgReward;
  uint32_t checksum;
};

static_assert(offsetof(RLSaveData, ballEp) == sizeof(RLSaveDataV11) - sizeof(uint32_t),
              "RLSaveData V12 prefix must match V11 layout");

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
  AI_RL = 2 // Pure on-device Hybrid AI: Agent 1 TinyNN + Agent 2/3 Tabular Q-Learning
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
  (void)mode;
  return "rl";
}

struct GameConfig {
  int   arenaWidth       = GAME_WIDTH;  // 16 LEDs wide (Panels 0 & 1)
  int   arenaHeight      = GAME_HEIGHT; // 8 LEDs tall
  int   paddleWidth      = 3;           // Exactly 3 illuminated LEDs
  int   paddleY          = 7;           // Bottom row of game arena
  float ballRadius       = 0.5f;        // Single LED visual representation

  float gravity           = 9.81f;       // Real Earth gravity (rows / s^2)
  float initVelX          = 4.2f;        // Initial horizontal velocity (cols / s)
  float initVelY          = -8.5f;       // Initial upward launch velocity (rows / s)
  float minBounceVelY     = 8.5f;        // Retained for save/UI compatibility
  float maxBounceVelY     = 11.0f;       // Retained for save/UI compatibility
  float maxVelX           = 12.0f;       // Retained for UI/config compatibility
  float wallDamping       = 0.99f;       // Wall/ceiling coefficient of restitution (0..1)
  float paddleRestitution = 1.00f;       // Elastic tray normal restitution (keeps bounces alive)
  float ballRestitution   = 0.90f;       // Slight damping on ball-to-ball impacts (0..1)
  float paddleFriction    = 0.10f;       // Smooth tray Coulomb friction
  float wallFriction      = 0.08f;       // Wall/ceiling/ball tangential friction coupling spin
  float airDragCoeff      = 0.025f;      // Excess-speed air drag (applied only above 12 c/s)
  float paddleMaxBounceVx = 10.0f;       // Max tray velocity transferred into a bounce (c/s)
  float minBounceApexRows = 4.2f;        // Powered-tray floor so bounces never die out (rows)
  float maxBallSpeed      = 16.0f;       // Terminal velocity cap for ball speed (c/s)
  float maxBallSpin       = 20.0f;       // Max angular velocity magnitude (rad/s)
  float randomVariation   = 0.0f;        // Unused in real-world physics (kept for save compat)

  float speedScalePerHit  = 0.0f;        // Unused in real-world physics (time scaled uniformly)
  float maxSpeedScale     = 2.50f;       // Playable, reactable LED matrix speed cap
  float minSpeedScale     = 0.50f;       // Playable speed floor
  float paddleMoveSpeed  = 13.0f;       // Initial tray speed (AI adjusts freely!)
  bool  autoPlayDefault  = true;        // ESP32 AI plays automatically by default
  GameAIMode defaultAIMode = AI_RL;     // Start in live RL training mode!

  unsigned long countdownMs   = 900UL;  // Quick 3-2-1 countdown on start
  unsigned long restartAnimMs = 360UL;  // Wipe transition before relaunch
  unsigned long autoRestartMs = 2100UL; // Readable score display (~1.3s digits) before next RL episode
};

// =======================================================================
// 2. BallPhysics: 100% Real-World 2D Rigid-Sphere Physics
//    - Uniform gravity across all balls (no per-ball gravity warping)
//    - Uniform time scaling (simDt = dt * levelSpeed)
//    - Exact constant-acceleration kinematics (no Euler energy drift)
//    - Solid-sphere spin (omega, I = 2/5 m R^2) + Coulomb friction on
//      walls, ceiling, moving paddle (flat + rounded endcaps) & ball pairs
//    - Quadratic air drag, rubber restitution, bounded bounce impulse & terminal speed
// =======================================================================
class BallPhysics {
public:
  bool  active     = false;
  float ballX      = 7.5f;
  float ballY      = 5.0f;
  float velocityX  = 0.0f;
  float velocityY  = 0.0f;
  float omega      = 0.0f;  // Angular velocity (rad/s, clockwise-positive in +y-down coords)
  float gravity    = 9.81f;
  float speedScale = 1.0f;  // Mirrors world time scale for telemetry compatibility

  BallPhysics() {}

  void reset(const GameConfig &cfg, float startX, float startY, float speedMult = 1.0f, float dirSign = 0.0f) {
    active = true;
    gravity = cfg.gravity;
    speedScale = (speedMult < cfg.minSpeedScale) ? cfg.minSpeedScale
               : ((speedMult > cfg.maxSpeedScale) ? cfg.maxSpeedScale : speedMult);
    paddleCooldown = 0.0f;
    omega = 0.0f;

    float minX = 0.0f;
    float maxX = (float)(cfg.arenaWidth - 1);
    float maxSpawnY = (float)cfg.paddleY - 0.5f - cfg.ballRadius - 0.7f;
    ballX = constrainFloat(startX, minX + cfg.ballRadius, maxX - cfg.ballRadius);
    ballY = constrainFloat(startY, 0.5f, maxSpawnY);

    float dir = (dirSign != 0.0f) ? (dirSign > 0.0f ? 1.0f : -1.0f)
                                  : ((random(0, 2) == 0) ? -1.0f : 1.0f);
    velocityX = dir * cfg.initVelX;
    velocityY = cfg.initVelY;
  }

  void hoverAbovePaddle(const GameConfig &cfg, float paddleCenterX, unsigned long nowMs) {
    active = true;
    ballX = constrainFloat(paddleCenterX, 0.5f, (float)(cfg.arenaWidth - 1.5f));
    float bob = sinf((float)nowMs * 0.0055f) * 0.45f;
    ballY = (float)cfg.paddleY - 2.3f + bob;
    velocityX = 0.0f;
    velocityY = 0.0f;
    omega = 0.0f;
  }

  void setGravity(float g) {
    if (isfinite(g) && g >= 2.0f && g <= 60.0f) gravity = g;
  }

  // Step the entire multi-ball physical world in synchronized sub-steps
  static void stepWorld(BallPhysics *arr,
                        int count,
                        float totalSimDt,
                        const GameConfig &cfg,
                        float paddleX,
                        float paddleVelX,
                        float levelSpeedMult,
                        int &hitCount,
                        bool &anyMiss) {
    hitCount = 0;
    anyMiss = false;
    if (!arr || count <= 0 || totalSimDt <= 0.0f) return;
    if (totalSimDt > 0.25f) totalSimDt = 0.25f;

    float maxSpeedEst = fabsf(paddleVelX);
    for (int i = 0; i < count; i++) {
      if (!arr[i].active) continue;
      arr[i].gravity = cfg.gravity;
      arr[i].speedScale = levelSpeedMult;
      if (!isfinite(arr[i].omega)) arr[i].omega = 0.0f;
      float s = fmaxf(fabsf(arr[i].velocityX), fabsf(arr[i].velocityY) + cfg.gravity * totalSimDt);
      if (s > maxSpeedEst) maxSpeedEst = s;
    }

    int steps = (int)ceilf((maxSpeedEst * totalSimDt) / 0.12f);
    if (steps < 1) steps = 1;
    if (steps > 128) steps = 128;
    const float stepDt = totalSimDt / (float)steps;

    for (int s = 0; s < steps; s++) {
      for (int i = 0; i < count; i++) {
        if (!arr[i].active) continue;
        bool hp = false, hw = false, miss = false;
        arr[i].updateSubstep(stepDt, cfg, paddleX, paddleVelX, hp, hw, miss);
        if (hp) hitCount++;
        if (miss) anyMiss = true;
      }
      if (count >= 2) {
        resolveBallCollisions(arr, count, cfg);
      }
      if (anyMiss) return;
    }
  }

  // Single-ball wrapper using real-world uniform time step (simDt = deltaTime * levelSpeedMult)
  void update(float deltaTime,
              const GameConfig &cfg,
              float paddleX,
              float levelSpeedMult,
              int score,
              bool &hitPaddle,
              bool &hitWall,
              bool &missedBottom,
              float paddleVelX = 0.0f) {
    (void)score;
    hitPaddle = false;
    hitWall = false;
    missedBottom = false;

    if (!active || deltaTime <= 0.0f) return;
    float totalSimDt = deltaTime * fmaxf(levelSpeedMult, cfg.minSpeedScale);
    if (totalSimDt > 0.25f) totalSimDt = 0.25f;

    gravity = cfg.gravity;
    speedScale = levelSpeedMult;
    if (!isfinite(omega)) omega = 0.0f;

    float speedEst = fmaxf(fabsf(paddleVelX), fmaxf(fabsf(velocityX), fabsf(velocityY) + gravity * totalSimDt));
    int steps = (int)ceilf((speedEst * totalSimDt) / 0.12f);
    if (steps < 1) steps = 1;
    if (steps > 128) steps = 128;
    const float stepDt = totalSimDt / (float)steps;

    for (int i = 0; i < steps; i++) {
      bool hp = false, hw = false, miss = false;
      updateSubstep(stepDt, cfg, paddleX, paddleVelX, hp, hw, miss);
      if (hp) hitPaddle = true;
      if (hw) hitWall = true;
      if (miss) { missedBottom = true; return; }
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

private:
  float paddleCooldown = 0.0f;

  static float constrainFloat(float v, float lo, float hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
  }

  // Enforce physical terminal speed & spin ceilings (prevents teleporting edge-clips)
  void clampSpeedAndSpin(const GameConfig &cfg) {
    if (cfg.maxBallSpeed > 1.0f) {
      float spdSq = velocityX * velocityX + velocityY * velocityY;
      float maxSq = cfg.maxBallSpeed * cfg.maxBallSpeed;
      if (spdSq > maxSq) {
        float scale = cfg.maxBallSpeed / sqrtf(spdSq);
        velocityX *= scale;
        velocityY *= scale;
      }
    }
    if (cfg.maxBallSpin > 0.1f) {
      omega = constrainFloat(omega, -cfg.maxBallSpin, cfg.maxBallSpin);
    }
  }

  // Real wall & ceiling reflection with restitution & solid-sphere spin friction
  bool resolveWalls(const GameConfig &cfg) {
    bool hit = false;
    const float minX = 0.0f;
    const float maxX = (float)(cfg.arenaWidth - 1);
    const float minY = 0.0f;
    const float R = (cfg.ballRadius > 0.05f) ? cfg.ballRadius : 0.5f;
    const float e = constrainFloat(cfg.wallDamping, 0.0f, 1.0f);
    const float mu = constrainFloat(cfg.wallFriction, 0.0f, 1.5f);

    if (ballX < minX) {
      ballX = constrainFloat(-ballX, minX, maxX);
      if (velocityX < 0.0f) {
        float vn = fabsf(velocityX);
        velocityX = vn * e;
        float jn = (1.0f + e) * vn;
        float vcy = velocityY - omega * R; // contact r = (-R, 0)
        float jt = constrainFloat(-(2.0f / 7.0f) * vcy, -mu * jn, mu * jn);
        velocityY += jt;
        omega -= (2.5f / R) * jt;
      }
      hit = true;
    } else if (ballX > maxX) {
      ballX = constrainFloat(2.0f * maxX - ballX, minX, maxX);
      if (velocityX > 0.0f) {
        float vn = fabsf(velocityX);
        velocityX = -vn * e;
        float jn = (1.0f + e) * vn;
        float vcy = velocityY + omega * R; // contact r = (+R, 0)
        float jt = constrainFloat(-(2.0f / 7.0f) * vcy, -mu * jn, mu * jn);
        velocityY += jt;
        omega += (2.5f / R) * jt;
      }
      hit = true;
    }

    if (ballY < minY) {
      ballY = constrainFloat(-ballY, minY, (float)cfg.paddleY);
      if (velocityY < 0.0f) {
        float vn = fabsf(velocityY);
        velocityY = vn * e;
        float jn = (1.0f + e) * vn;
        float vcx = velocityX + omega * R; // contact r = (0, -R)
        float jt = constrainFloat(-(2.0f / 7.0f) * vcx, -mu * jn, mu * jn);
        velocityX += jt;
        omega += (2.5f / R) * jt;
      }
      hit = true;
    }

    return hit;
  }

  // Exact constant-gravity sub-step + walls + capsule paddle (flat top + rounded endcaps)
  void updateSubstep(float stepDt,
                     const GameConfig &cfg,
                     float paddleX,
                     float paddleVelX,
                     bool &hitPaddle,
                     bool &hitWall,
                     bool &missedBottom) {
    hitPaddle = false;
    hitWall = false;
    missedBottom = false;

    if (paddleCooldown > 0.0f) {
      paddleCooldown -= stepDt;
      if (paddleCooldown < 0.0f) paddleCooldown = 0.0f;
    }

    // Exact kinematics under constant downward gravity (zero Euler energy drift)
    ballX += velocityX * stepDt;
    ballY += velocityY * stepDt + 0.5f * gravity * stepDt * stepDt;
    velocityY += gravity * stepDt;

    // Excess-speed air drag: normal rallies keep full bounce height, fast spikes bleed off naturally
    if (cfg.airDragCoeff > 0.0f) {
      float speed = sqrtf(velocityX * velocityX + velocityY * velocityY);
      if (speed > 12.0f) {
        float excess = speed - 12.0f;
        float drag = 1.0f / (1.0f + cfg.airDragCoeff * excess * stepDt);
        velocityX *= drag;
        velocityY *= drag;
      }
      omega /= (1.0f + 0.06f * stepDt);
    }

    if (resolveWalls(cfg)) hitWall = true;

    // Capsule paddle collision: flat horizontal top [paddleX..paddleX+width-1] + rounded endcaps
    const float R = (cfg.ballRadius > 0.05f) ? cfg.ballRadius : 0.5f;
    const float paddleTopY = (float)cfg.paddleY - 0.5f;
    const float segLeft = paddleX;
    const float segRight = paddleX + (float)(cfg.paddleWidth - 1);

    if (paddleCooldown <= 0.0f && ballY <= paddleTopY + 0.15f) {
      float closestX = constrainFloat(ballX, segLeft, segRight);
      float dx = ballX - closestX;
      float dy = ballY - paddleTopY;
      float distSq = dx * dx + dy * dy;

      if (distSq <= R * R) {
        float nx = 0.0f, ny = -1.0f;
        float dist = sqrtf(distSq);
        if (dist > 1e-5f) {
          nx = dx / dist;
          ny = dy / dist;
        }

        // Clamp tray velocity transferred during bounce so fast catches don't launch balls
        float bouncePaddleVx = constrainFloat(paddleVelX, -cfg.paddleMaxBounceVx, cfg.paddleMaxBounceVx);

        // Relative velocity at contact against moving paddle (paddleVelY = 0)
        float rvx = velocityX - bouncePaddleVx;
        float rvy = velocityY;
        float vn = rvx * nx + rvy * ny;

        if (vn < 0.0f) {
          // Separate ball flush to paddle surface
          ballX = constrainFloat(closestX + nx * R, 0.0f, (float)(cfg.arenaWidth - 1));
          ballY = constrainFloat(paddleTopY + ny * R, 0.0f, (float)cfg.paddleY);

          const float e = constrainFloat(cfg.paddleRestitution, 0.0f, 1.0f);
          const float mu = constrainFloat(cfg.paddleFriction, 0.0f, 1.5f);

          // Normal impulse (massive driven paddle)
          float jn = -(1.0f + e) * vn;
          velocityX += jn * nx;
          velocityY += jn * ny;

          // Tangential Coulomb friction with solid-sphere spin (I = 2/5 m R^2)
          // Tangent t = (-ny, nx) -> for flat top n=(0,-1), t=(1,0)
          float tx = -ny;
          float ty = nx;
          float postRvx = velocityX - bouncePaddleVx;
          float postRvy = velocityY;
          float vt = (postRvx * tx + postRvy * ty) - omega * R;
          float jt = constrainFloat(-(2.0f / 7.0f) * vt, -mu * jn, mu * jn);
          velocityX += jt * tx;
          velocityY += jt * ty;
          omega -= (2.5f / R) * jt;

          // Powered-tray spring floor: guarantees bounces never decay and die out on the 8-row matrix
          if (ny < -0.7f && cfg.minBounceApexRows > 0.5f) {
            float minUpVy = sqrtf(2.0f * gravity * cfg.minBounceApexRows);
            if (velocityY > -minUpVy) velocityY = -minUpVy;
          }

          clampSpeedAndSpin(cfg);
          paddleCooldown = 0.015f;
          hitPaddle = true;
          return;
        }
      }
    }

    clampSpeedAndSpin(cfg);

    if (ballY > (float)cfg.paddleY + 0.45f) {
      ballY = (float)cfg.paddleY;
      missedBottom = true;
    }
  }

  // Real 2D equal-mass rigid-sphere collision with restitution, Coulomb friction & spin
  static void resolveBallCollisions(BallPhysics *arr, int count, const GameConfig &cfg) {
    const float R = (cfg.ballRadius > 0.05f) ? cfg.ballRadius : 0.5f;
    const float minDist = 2.0f * R;
    const float minDistSq = minDist * minDist;
    const float e = constrainFloat(cfg.ballRestitution, 0.0f, 1.0f);
    const float mu = constrainFloat(cfg.wallFriction, 0.0f, 1.5f);
    const float minX = 0.0f;
    const float maxX = (float)(cfg.arenaWidth - 1);
    const float minY = 0.0f;
    const float maxY = (float)cfg.paddleY;

    for (int i = 0; i < count; i++) {
      if (!arr[i].active) continue;
      for (int j = i + 1; j < count; j++) {
        if (!arr[j].active) continue;

        float dx = arr[j].ballX - arr[i].ballX;
        float dy = arr[j].ballY - arr[i].ballY;
        float distSq = dx * dx + dy * dy;
        if (distSq >= minDistSq) continue;

        float nx = 1.0f, ny = 0.0f;
        float dist = sqrtf(distSq);
        if (dist > 1e-5f) {
          nx = dx / dist;
          ny = dy / dist;
        }

        // Positional separation (equal mass)
        float halfOverlap = 0.5f * (minDist - dist);
        arr[i].ballX = constrainFloat(arr[i].ballX - nx * halfOverlap, minX, maxX);
        arr[i].ballY = constrainFloat(arr[i].ballY - ny * halfOverlap, minY, maxY);
        arr[j].ballX = constrainFloat(arr[j].ballX + nx * halfOverlap, minX, maxX);
        arr[j].ballY = constrainFloat(arr[j].ballY + ny * halfOverlap, minY, maxY);

        float rvx = arr[j].velocityX - arr[i].velocityX;
        float rvy = arr[j].velocityY - arr[i].velocityY;
        float vn = rvx * nx + rvy * ny;
        if (vn >= 0.0f) continue;

        // Equal-mass normal impulse
        float jn = -0.5f * (1.0f + e) * vn;
        arr[i].velocityX -= jn * nx;
        arr[i].velocityY -= jn * ny;
        arr[j].velocityX += jn * nx;
        arr[j].velocityY += jn * ny;

        // Tangential friction coupling solid-sphere spin (1/m_eff,t = 7)
        float tx = -ny;
        float ty = nx;
        float vt = ((arr[j].velocityX - arr[i].velocityX) * tx
                  + (arr[j].velocityY - arr[i].velocityY) * ty)
                  - R * (arr[i].omega + arr[j].omega);
        float jt = constrainFloat(-vt / 7.0f, -mu * jn, mu * jn);
        arr[i].velocityX -= jt * tx;
        arr[i].velocityY -= jt * ty;
        arr[j].velocityX += jt * tx;
        arr[j].velocityY += jt * ty;
        arr[i].omega -= (2.5f / R) * jt;
        arr[j].omega -= (2.5f / R) * jt;
        arr[i].clampSpeedAndSpin(cfg);
        arr[j].clampSpeedAndSpin(cfg);
      }
    }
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
// 5. TinyNNAgent: On-Device Tiny Neural Network (DQN-lite, ESP32-C3 Friendly)
//    - 12 inputs (Ball 1/2/3 wall-folded landing X & TTL + tray pos/width)
//      -> 20 tanh hidden -> 5 catch-offset actions (EDGE L .. EDGE R)
//    - Total weights: 365 floats (~1.46 KB, persisted to SPIFFS every 90s)
//    - RAM replay buffer: 192 transitions (~19.5 KB BSS, trains live slowly!)
// =======================================================================
class TinyNNAgent {
public:
  float alpha       = 0.008f; // Learning rate (SGD with Huber clip ±2.0)
  float gamma       = 0.90f;  // Discount factor across upcoming catches
  float epsilon     = 0.90f;  // Starts exploring freely (learns live over days!)
  float minEpsilon  = 0.03f;  // Keeps mild ongoing discovery
  float decayFactor = 0.9997f;// Smooth multi-day per-episode decay (~10k eps to settle)

  int   episodes     = 0;
  int   wins         = 0;
  int   totalCatches = 0;
  int32_t trainSteps = 0;
  float lastEpReward = 0.0f;
  float avgReward    = 0.0f;
  float avgLoss      = 0.0f;

  // Pending transition between live decision ticks
  bool  hasPrev      = false;
  float prevState[NN_IN_DIM];
  int   prevAction   = 2;
  float epRewardAcc  = 0.0f;

  TinyNNAgent() {
    rngState = 0xA5A51234UL;
    resetBrain();
  }

  void resetBrain() {
    float s1 = sqrtf(1.0f / (float)NN_IN_DIM);
    float s2 = sqrtf(1.0f / (float)NN_HID_DIM);
    for (int h = 0; h < NN_HID_DIM; h++) {
      b1[h] = 0.0f;
      for (int i = 0; i < NN_IN_DIM; i++) {
        w1[h][i] = randUniform(-s1, s1);
      }
    }
    for (int o = 0; o < NN_OUT_DIM; o++) {
      b2[o] = 0.0f;
      for (int h = 0; h < NN_HID_DIM; h++) {
        w2[o][h] = randUniform(-s2, s2);
      }
    }
    syncTarget(1.0f);
    replayHead = 0;
    replaySize = 0;
    trainSteps = 0;
    for (int a = 0; a < NN_OUT_DIM; a++) recentActCount[a] = 0;
    epsilon = 0.90f;
    episodes = 0;
    wins = 0;
    totalCatches = 0;
    lastEpReward = 0.0f;
    avgReward = 0.0f;
    avgLoss = 0.0f;
    resetEpisode();
  }

  void resetEpisode() {
    hasPrev = false;
    prevAction = 2;
    epRewardAcc = 0.0f;
    for (int i = 0; i < NN_IN_DIM; i++) prevState[i] = 0.0f;
  }

  void boostExploration(float floorEps) {
    float cap = (episodes > 2000) ? (floorEps * 0.40f) : floorEps;
    if (cap < minEpsilon) cap = minEpsilon;
    if (epsilon < cap) epsilon = cap;
  }

  // Smart hybrid schedule: every 5 rounds, 4 run in Exam Mode (pure greedy)
  // and 1 runs in Training Mode (epsilon-greedy exploration).
  bool isExamEpisode() const {
    return (episodes % 5) != 0;
  }

  // Exact mirror-folded horizontal wall reflection for landing prediction
  static float foldWallX(float x, float maxX) {
    float period = 2.0f * maxX;
    if (period <= 0.0f) return 0.0f;
    float r = fmodf(x, period);
    if (r < 0.0f) r += period;
    return (r <= maxX) ? r : (period - r);
  }

  static void predictLanding(const BallPhysics &b, const GameConfig &cfg, float &landX, float &ttl) {
    float R = (cfg.ballRadius > 0.05f) ? cfg.ballRadius : 0.5f;
    float targetY = (float)cfg.paddleY - 0.5f - R;
    float dy = targetY - b.ballY;
    float g = (b.gravity > 0.5f) ? b.gravity : cfg.gravity;
    float vy = b.velocityY;
    if (dy <= 0.0f && vy >= 0.0f) {
      ttl = 0.0f;
    } else {
      float disc = vy * vy + 2.0f * g * dy;
      ttl = (disc < 0.0f) ? 0.0f : ((-vy + sqrtf(disc)) / g);
      if (ttl < 0.0f) ttl = 0.0f;
    }
    if (ttl > 2.5f) ttl = 2.5f;
    landX = foldWallX(b.ballX + b.velocityX * ttl, (float)(cfg.arenaWidth - 1));
  }

  // Encode all 1..3 active balls sorted by predicted arrival time (TTL)
  static void encodeState(const BallPhysics *arr, int count, const GameConfig &cfg,
                          float paddleCenterX, float *out,
                          int &outUrgIdx, float &outLx1, float &outLx2, bool &outHas2) {
    float lx[GAME_MAX_BALLS];
    float ttl[GAME_MAX_BALLS];
    int ord[GAME_MAX_BALLS] = {0, 1, 2};
    int valid = 0;
    for (int i = 0; i < count && i < GAME_MAX_BALLS; i++) {
      if (!arr[i].active) continue;
      predictLanding(arr[i], cfg, lx[valid], ttl[valid]);
      ord[valid] = i;
      valid++;
    }
    if (valid <= 0) {
      for (int k = 0; k < NN_IN_DIM; k++) out[k] = 0.0f;
      outUrgIdx = 0; outLx1 = paddleCenterX; outLx2 = paddleCenterX; outHas2 = false;
      return;
    }
    for (int i = 0; i < valid; i++) {
      for (int j = i + 1; j < valid; j++) {
        if (ttl[j] < ttl[i]) {
          float tl = lx[i]; lx[i] = lx[j]; lx[j] = tl;
          float tt = ttl[i]; ttl[i] = ttl[j]; ttl[j] = tt;
          int ti = ord[i]; ord[i] = ord[j]; ord[j] = ti;
        }
      }
    }

    outUrgIdx = ord[0];
    outLx1 = lx[0];
    float t1 = ttl[0];
    out[0] = (lx[0] - paddleCenterX) / 8.0f;
    out[1] = t1 / 1.5f;
    out[2] = (arr[ord[0]].ballX - paddleCenterX) / 8.0f;
    out[3] = arr[ord[0]].ballY / 7.0f;

    if (valid >= 2) {
      outHas2 = true;
      outLx2 = lx[1];
      out[4] = (lx[1] - lx[0]) / 10.0f;
      out[5] = (ttl[1] - t1) / 1.5f;
      out[6] = 1.0f;
    } else {
      outHas2 = false;
      outLx2 = lx[0];
      out[4] = out[5] = out[6] = 0.0f;
    }

    if (valid >= 3) {
      out[7] = (lx[2] - lx[0]) / 10.0f;
      out[8] = (ttl[2] - t1) / 1.5f;
      out[9] = 1.0f;
    } else {
      out[7] = out[8] = out[9] = 0.0f;
    }

    out[10] = (paddleCenterX - 7.5f) / 7.5f;
    out[11] = ((float)cfg.paddleWidth - 4.0f) / 2.0f;
  }

  // Convert NN action [0..4] to safe catch target X under Ball 1 (with edge room for B2/B3)
  static float actionToAimX(int action, float lx1, const GameConfig &cfg) {
    static const float kFrac[NN_OUT_DIM] = {-1.0f, -0.5f, 0.0f, 0.5f, 1.0f};
    if (action < 0) action = 0;
    if (action >= NN_OUT_DIM) action = NN_OUT_DIM - 1;
    float safeHalf = (float)(cfg.paddleWidth - 1) * 0.5f - 0.55f;
    if (safeHalf < 0.0f) safeHalf = 0.0f;
    return lx1 + kFrac[action] * safeHalf;
  }

  static const char *actionName(int a) {
    switch (a) {
      case 0:  return "EDGE L";
      case 1:  return "MID L";
      case 2:  return "CENTER";
      case 3:  return "MID R";
      case 4:  return "EDGE R";
      default: return "CENTER";
    }
  }

  int chooseAction(const float *stateVec, bool greedyExam = false) {
    int chosen = 2;
    if (!greedyExam && randUniform(0.0f, 1.0f) < epsilon) {
      chosen = (int)(nextRand() % (uint32_t)NN_OUT_DIM);
    } else {
      float hid[NN_HID_DIM], q[NN_OUT_DIM];
      forward(stateVec, hid, q, false);
      chosen = 2;
      for (int o = 0; o < NN_OUT_DIM; o++) {
        if (q[o] > q[chosen]) chosen = o;
      }
    }
    if (recentActCount[chosen] < 65000U) recentActCount[chosen]++;
    return chosen;
  }

  void pushTransition(const float *s, int a, float r, const float *ns, bool terminal) {
    Transition &t = replay[replayHead];
    memcpy(t.s, s, sizeof(float) * NN_IN_DIM);
    memcpy(t.ns, ns, sizeof(float) * NN_IN_DIM);
    t.r = r;
    t.a = (int8_t)((a < 0) ? 0 : ((a >= NN_OUT_DIM) ? (NN_OUT_DIM - 1) : a));
    t.done = terminal ? 1 : 0;
    replayHead = (replayHead + 1) % NN_REPLAY_CAP;
    if (replaySize < NN_REPLAY_CAP) replaySize++;
    epRewardAcc += r;
  }

  void trainMiniBatch(int batchSize = 4) {
    if (replaySize < 32) return;
    float hid[NN_HID_DIM], q[NN_OUT_DIM], th[NN_HID_DIM], tq[NN_OUT_DIM], dh[NN_HID_DIM];
    float invB = 1.0f / (float)batchSize;
    float lr = (alpha < 0.0005f) ? 0.0005f : ((alpha > 0.03f) ? 0.03f : alpha);
    float batchErrSum = 0.0f;

    for (int b = 0; b < batchSize; b++) {
      const Transition &tr = replay[nextRand() % (uint32_t)replaySize];
      float target = tr.r;
      if (!tr.done) {
        // Double-DQN style: online picks argmax next action, soft target evaluates it
        forward(tr.ns, hid, q, false);
        int bn = 0;
        for (int o = 1; o < NN_OUT_DIM; o++) {
          if (q[o] > q[bn]) bn = o;
        }
        forward(tr.ns, th, tq, true);
        target += gamma * tq[bn];
      }

      forward(tr.s, hid, q, false);
      float err = q[tr.a] - target;
      float absErr = fabsf(err);
      batchErrSum += (absErr > 20.0f ? 20.0f : absErr);
      // Huber gradient clip for rock-solid multi-day stability on ESP32-C3
      if (err > 2.0f) err = 2.0f;
      if (err < -2.0f) err = -2.0f;
      float gOut = lr * invB * err;

      for (int h = 0; h < NN_HID_DIM; h++) {
        dh[h] = w2[tr.a][h] * gOut * (1.0f - hid[h] * hid[h]);
        float nw = w2[tr.a][h] - gOut * hid[h];
        w2[tr.a][h] = isfinite(nw) ? ((nw > 8.0f) ? 8.0f : ((nw < -8.0f) ? -8.0f : nw)) : 0.0f;
      }
      float nb2 = b2[tr.a] - gOut;
      b2[tr.a] = isfinite(nb2) ? ((nb2 > 8.0f) ? 8.0f : ((nb2 < -8.0f) ? -8.0f : nb2)) : 0.0f;

      for (int h = 0; h < NN_HID_DIM; h++) {
        float gh = dh[h];
        float nb1 = b1[h] - gh;
        b1[h] = isfinite(nb1) ? ((nb1 > 8.0f) ? 8.0f : ((nb1 < -8.0f) ? -8.0f : nb1)) : 0.0f;
        for (int i = 0; i < NN_IN_DIM; i++) {
          float nw1 = w1[h][i] - gh * tr.s[i];
          w1[h][i] = isfinite(nw1) ? ((nw1 > 8.0f) ? 8.0f : ((nw1 < -8.0f) ? -8.0f : nw1)) : 0.0f;
        }
      }
    }

    float batchLoss = batchErrSum * invB;
    avgLoss = (trainSteps == 0) ? batchLoss : (avgLoss * 0.92f + batchLoss * 0.08f);
    trainSteps++;
    if ((trainSteps % 20) == 0) syncTarget(0.08f);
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

  // Training maturity % (100% around ~10,000 live updates)
  int getKnowledgePercent() const {
    int p = (int)((trainSteps * 100L) / 10000L);
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    return p;
  }

  // Replay buffer fill %
  int getCoveragePercent() const {
    return (replaySize * 100) / NN_REPLAY_CAP;
  }

  // Action diversity % (how evenly all 5 catch offsets are used)
  int getUniformityPercent() const {
    uint32_t sum = 0;
    for (int a = 0; a < NN_OUT_DIM; a++) sum += recentActCount[a];
    if (sum == 0) return 0;
    int active = 0;
    for (int a = 0; a < NN_OUT_DIM; a++) {
      if (recentActCount[a] * 25U >= sum) active++;
    }
    return (active * 100) / NN_OUT_DIM;
  }

  int getReplaySize() const { return replaySize; }

  void exportWeights(float *outBuf) const {
    int idx = 0;
    for (int h = 0; h < NN_HID_DIM; h++)
      for (int i = 0; i < NN_IN_DIM; i++) outBuf[idx++] = w1[h][i];
    for (int h = 0; h < NN_HID_DIM; h++) outBuf[idx++] = b1[h];
    for (int o = 0; o < NN_OUT_DIM; o++)
      for (int h = 0; h < NN_HID_DIM; h++) outBuf[idx++] = w2[o][h];
    for (int o = 0; o < NN_OUT_DIM; o++) outBuf[idx++] = b2[o];
  }

  void importWeights(const float *inBuf) {
    int idx = 0;
    for (int h = 0; h < NN_HID_DIM; h++)
      for (int i = 0; i < NN_IN_DIM; i++) {
        float v = inBuf[idx++];
        w1[h][i] = (isfinite(v) && fabsf(v) <= 8.0f) ? v : 0.0f;
      }
    for (int h = 0; h < NN_HID_DIM; h++) {
      float v = inBuf[idx++];
      b1[h] = (isfinite(v) && fabsf(v) <= 8.0f) ? v : 0.0f;
    }
    for (int o = 0; o < NN_OUT_DIM; o++)
      for (int h = 0; h < NN_HID_DIM; h++) {
        float v = inBuf[idx++];
        w2[o][h] = (isfinite(v) && fabsf(v) <= 8.0f) ? v : 0.0f;
      }
    for (int o = 0; o < NN_OUT_DIM; o++) {
      float v = inBuf[idx++];
      b2[o] = (isfinite(v) && fabsf(v) <= 8.0f) ? v : 0.0f;
    }
    syncTarget(1.0f);
    replayHead = 0;
    replaySize = 0;
  }

private:
  struct Transition {
    float   s[NN_IN_DIM];
    float   ns[NN_IN_DIM];
    float   r;
    int8_t  a;
    uint8_t done;
  };

  float    w1[NN_HID_DIM][NN_IN_DIM];
  float    b1[NN_HID_DIM];
  float    w2[NN_OUT_DIM][NN_HID_DIM];
  float    b2[NN_OUT_DIM];
  float    tw1[NN_HID_DIM][NN_IN_DIM];
  float    tb1[NN_HID_DIM];
  float    tw2[NN_OUT_DIM][NN_HID_DIM];
  float    tb2[NN_OUT_DIM];
  Transition replay[NN_REPLAY_CAP];
  int      replayHead = 0;
  int      replaySize = 0;
  uint16_t recentActCount[NN_OUT_DIM];
  uint32_t rngState = 0xA5A51234UL;

  uint32_t nextRand() {
    uint32_t x = rngState;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    rngState = x ? x : 0xA5A51234UL;
    return rngState;
  }

  float randUniform(float lo, float hi) {
    return lo + (hi - lo) * ((float)(nextRand() & 0xFFFFFFUL) / (float)0x1000000UL);
  }

  void syncTarget(float tau) {
    float inv = 1.0f - tau;
    for (int h = 0; h < NN_HID_DIM; h++) {
      tb1[h] = inv * tb1[h] + tau * b1[h];
      for (int i = 0; i < NN_IN_DIM; i++) tw1[h][i] = inv * tw1[h][i] + tau * w1[h][i];
    }
    for (int o = 0; o < NN_OUT_DIM; o++) {
      tb2[o] = inv * tb2[o] + tau * b2[o];
      for (int h = 0; h < NN_HID_DIM; h++) tw2[o][h] = inv * tw2[o][h] + tau * w2[o][h];
    }
  }

  void forward(const float *x, float *hid, float *q, bool useTarget) const {
    for (int h = 0; h < NN_HID_DIM; h++) {
      float sum = useTarget ? tb1[h] : b1[h];
      const float *row = useTarget ? tw1[h] : w1[h];
      for (int i = 0; i < NN_IN_DIM; i++) sum += row[i] * x[i];
      hid[h] = tanhf(sum);
    }
    for (int o = 0; o < NN_OUT_DIM; o++) {
      float sum = useTarget ? tb2[o] : b2[o];
      const float *row = useTarget ? tw2[o] : w2[o];
      for (int h = 0; h < NN_HID_DIM; h++) sum += row[h] * hid[h];
      q[o] = sum;
    }
  }
};

// =======================================================================
// 5B. MetaQLearningAgent: Real On-Device Tabular Q-Learning for Arena Control
//     - Controls balls, tray width, gravity, arc & Agent 1 RL params via reward
//     - Speed/speed-mult/tray-speed handed off to Agent 3 (SpeedQLearningAgent)
//     - 30 states x 10 actions = 300 floats (~1.2 KB RAM)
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
      case 0: return "HOLD";
      case 1: return "BALL +1";
      case 2: return "BALL -1";
      case 3: return "TRAY -1";
      case 4: return "TRAY +1";
      case 5: return "GRAV UP";
      case 6: return "GRAV DN";
      case 7: return "VX/ARC+";
      case 8: return "VX/ARC-";
      case 9: return "RL TUNE";
      default: return "HOLD";
    }
  }

private:
  float   qTable[META_NUM_STATES][META_NUM_ACTIONS];
  uint8_t visits[META_NUM_STATES][META_NUM_ACTIONS];
};

// =======================================================================
// 5C. SpeedQLearningAgent: Dual-Rate On-Device Tabular Q-Learning Agent
//     - Fast 20ms loop: precise speed mult (currentTrayGear) control
//       144 states x 5 actions = 720 floats (~2.8 KB RAM)
//     - Macro 3-ep loop: game speed (levelSpeed) & tray move speed
//       36 states x 5 actions = 180 floats (~0.7 KB RAM)
//     - Total Agent 3 brain = 900 floats (~3.5 KB RAM)
// =======================================================================
class SpeedQLearningAgent {
public:
  // Macro loop hyperparameters (game speed & base tray speed, every 3 episodes)
  float alpha       = 0.20f;
  float gamma       = 0.90f;
  float epsilon     = 0.90f;
  float minEpsilon  = 0.08f;
  float decayFactor = 0.994f;

  int   decisions   = 0;
  float avgReward   = 0.0f;
  bool  hasPrev     = false;
  int   prevState   = 0;
  int   prevAction  = 0;
  float prevFitness = 0.0f;

  // Fast 20ms loop hyperparameters (speed mult / currentTrayGear)
  float fastAlpha       = 0.14f;
  float fastGamma       = 0.92f;
  float fastEpsilon     = 0.85f;
  float fastMinEpsilon  = 0.04f;
  float fastDecayFactor = 0.9994f;

  int   fastDecisions  = 0;
  float fastAvgReward  = 0.0f;
  bool  fastHasPrev    = false;
  int   fastPrevState  = 0;
  int   fastPrevAction = 0;
  float fastPrevAbsDx  = 0.0f;

  SpeedQLearningAgent() { reset(); }

  void reset() {
    for (int s = 0; s < SPEED_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) {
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

    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) {
        fastQTable[s][a] = 0.0f;
        fastVisits[s][a] = 0;
      }
    }
    fastEpsilon = 0.85f;
    fastDecisions = 0;
    fastAvgReward = 0.0f;
    resetFastEpisode();
  }

  void resetFastEpisode() {
    fastHasPrev = false;
    fastPrevState = 0;
    fastPrevAction = 0;
    fastPrevAbsDx = 0.0f;
  }

  void boostExploration(float floorEps) {
    if (floorEps < minEpsilon) floorEps = minEpsilon;
    if (epsilon < floorEps) epsilon = floorEps;
    float fFloor = floorEps * 0.8f;
    if (fFloor < fastMinEpsilon) fFloor = fastMinEpsilon;
    if (fastEpsilon < fFloor) fastEpsilon = fFloor;
  }

  // Macro state (game speed, speed mult, performance, base tray speed)
  int encodeState(float levelSpeed, float trayGear, float avgRatio, float winRate, float paddleMoveSpeed) const {
    int lBin = (levelSpeed < 1.5f) ? 0 : ((levelSpeed < 3.0f) ? 1 : 2);
    int gBin = (trayGear < 1.15f) ? 0 : 1;
    float perf = winRate * 0.6f + avgRatio * 0.4f;
    int pBin = (perf < 0.35f) ? 0 : ((perf < 0.70f) ? 1 : 2);
    int tBin = (paddleMoveSpeed < 22.0f) ? 0 : 1;
    return (((lBin * SPEED_GEAR_BINS + gBin) * SPEED_PERF_BINS + pBin) * SPEED_TRAY_BINS) + tBin;
  }

  // Fast 20ms state (|dx|, ball urgency, current speed mult, game speed)
  int encodeFastState(float absDx, float ballY, float vy, float trayGear, float levelSpeed) const {
    int dxBin = (absDx < 0.75f) ? 0 : ((absDx < 2.0f) ? 1 : ((absDx < 4.5f) ? 2 : 3));
    int uBin  = (vy < 0.0f) ? 0 : ((ballY < 4.5f) ? 1 : 2);
    int gBin  = (trayGear < 0.75f) ? 0 : ((trayGear < 1.25f) ? 1 : ((trayGear < 2.25f) ? 2 : 3));
    int lBin  = (levelSpeed < 1.5f) ? 0 : ((levelSpeed < 3.0f) ? 1 : 2);
    return (((dxBin * SPEED_FAST_URG_BINS + uBin) * SPEED_FAST_GEAR_BINS + gBin) * SPEED_FAST_LVL_BINS) + lBin;
  }

  int chooseAction(int state) const {
    if (state < 0) state = 0;
    if (state >= SPEED_NUM_STATES) state = SPEED_NUM_STATES - 1;

    float r = (float)random(0, 1000) / 1000.0f;
    if (r < epsilon) {
      uint8_t minV = visits[state][0];
      for (int a = 1; a < SPEED_NUM_ACTIONS; a++) {
        if (visits[state][a] < minV) minV = visits[state][a];
      }
      int cands[SPEED_NUM_ACTIONS];
      int n = 0;
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) {
        if (visits[state][a] == minV) cands[n++] = a;
      }
      return cands[random(0, n)];
    }

    float totalV = 1.0f;
    for (int a = 0; a < SPEED_NUM_ACTIONS; a++) totalV += (float)visits[state][a];
    float logT = logf(totalV + 1.0f);

    float bestScore = -1e9f;
    int bestAction = 0;
    for (int a = 0; a < SPEED_NUM_ACTIONS; a++) {
      float ucb = 0.55f * sqrtf(logT / ((float)visits[state][a] + 1.0f));
      float sc = qTable[state][a] + ucb;
      if (sc > bestScore) {
        bestScore = sc;
        bestAction = a;
      }
    }
    return bestAction;
  }

  int chooseFastAction(int state) const {
    if (state < 0) state = 0;
    if (state >= SPEED_FAST_NUM_STATES) state = SPEED_FAST_NUM_STATES - 1;

    float r = (float)random(0, 1000) / 1000.0f;
    if (r < fastEpsilon) {
      uint8_t minV = fastVisits[state][0];
      for (int a = 1; a < SPEED_FAST_NUM_ACTIONS; a++) {
        if (fastVisits[state][a] < minV) minV = fastVisits[state][a];
      }
      int cands[SPEED_FAST_NUM_ACTIONS];
      int n = 0;
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) {
        if (fastVisits[state][a] == minV) cands[n++] = a;
      }
      return cands[random(0, n)];
    }

    float totalV = 1.0f;
    for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) totalV += (float)fastVisits[state][a];
    float logT = logf(totalV + 1.0f);

    float bestScore = -1e9f;
    int bestAction = 0;
    for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) {
      float ucb = 0.30f * sqrtf(logT / ((float)fastVisits[state][a] + 1.0f));
      float sc = fastQTable[state][a] + ucb;
      if (sc > bestScore) {
        bestScore = sc;
        bestAction = a;
      }
    }
    return bestAction;
  }

  void learn(int state, int action, float reward, int nextState) {
    if (state < 0 || state >= SPEED_NUM_STATES || action < 0 || action >= SPEED_NUM_ACTIONS) return;
    if (nextState < 0) nextState = 0;
    if (nextState >= SPEED_NUM_STATES) nextState = SPEED_NUM_STATES - 1;
    if (visits[state][action] < 255) visits[state][action]++;

    float maxNextQ = qTable[nextState][0];
    for (int a = 1; a < SPEED_NUM_ACTIONS; a++) {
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

  void learnFast(int state, int action, float reward, int nextState, bool terminal) {
    if (state < 0 || state >= SPEED_FAST_NUM_STATES || action < 0 || action >= SPEED_FAST_NUM_ACTIONS) return;
    if (fastVisits[state][action] < 255) fastVisits[state][action]++;

    float maxNextQ = 0.0f;
    if (!terminal && nextState >= 0 && nextState < SPEED_FAST_NUM_STATES) {
      maxNextQ = fastQTable[nextState][0];
      for (int a = 1; a < SPEED_FAST_NUM_ACTIONS; a++) {
        if (fastQTable[nextState][a] > maxNextQ) maxNextQ = fastQTable[nextState][a];
      }
    }
    float target = reward + (terminal ? 0.0f : (fastGamma * maxNextQ));
    fastQTable[state][action] += fastAlpha * (target - fastQTable[state][action]);

    fastDecisions++;
    if (fastDecisions == 1) fastAvgReward = reward;
    else fastAvgReward = fastAvgReward * 0.95f + reward * 0.05f;

    fastEpsilon *= fastDecayFactor;
    if (fastEpsilon < fastMinEpsilon) fastEpsilon = fastMinEpsilon;
  }

  int getCoveragePercent() const {
    int seen = 0;
    for (int s = 0; s < SPEED_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) {
        if (visits[s][a] >= 1) seen++;
      }
    }
    return (seen * 100) / SPEED_TOTAL_Q;
  }

  int getFastCoveragePercent() const {
    int seen = 0;
    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) {
        if (fastVisits[s][a] >= 1) seen++;
      }
    }
    return (seen * 100) / SPEED_FAST_TOTAL_Q;
  }

  void exportQ(float *outBuf) const {
    int idx = 0;
    for (int s = 0; s < SPEED_NUM_STATES; s++)
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) outBuf[idx++] = qTable[s][a];
  }

  void importQ(const float *inBuf) {
    int idx = 0;
    for (int s = 0; s < SPEED_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) {
        float v = inBuf[idx++];
        if (!isfinite(v) || v > 500.0f || v < -500.0f) v = 0.0f;
        qTable[s][a] = v;
      }
    }
  }

  void exportVisits(uint8_t *outBuf) const {
    int idx = 0;
    for (int s = 0; s < SPEED_NUM_STATES; s++)
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) outBuf[idx++] = visits[s][a];
  }

  void importVisits(const uint8_t *inBuf) {
    int idx = 0;
    for (int s = 0; s < SPEED_NUM_STATES; s++)
      for (int a = 0; a < SPEED_NUM_ACTIONS; a++) visits[s][a] = inBuf[idx++];
  }

  void exportFastQ(float *outBuf) const {
    int idx = 0;
    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++)
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) outBuf[idx++] = fastQTable[s][a];
  }

  void importFastQ(const float *inBuf) {
    int idx = 0;
    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++) {
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) {
        float v = inBuf[idx++];
        if (!isfinite(v) || v > 500.0f || v < -500.0f) v = 0.0f;
        fastQTable[s][a] = v;
      }
    }
  }

  void exportFastVisits(uint8_t *outBuf) const {
    int idx = 0;
    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++)
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) outBuf[idx++] = fastVisits[s][a];
  }

  void importFastVisits(const uint8_t *inBuf) {
    int idx = 0;
    for (int s = 0; s < SPEED_FAST_NUM_STATES; s++)
      for (int a = 0; a < SPEED_FAST_NUM_ACTIONS; a++) fastVisits[s][a] = inBuf[idx++];
  }

  static const char *actionName(int a) {
    switch (a) {
      case 0:  return "HOLD";
      case 1:  return "GAME SPD+";
      case 2:  return "GAME SPD-";
      case 3:  return "TRAY SPD+";
      case 4:  return "TRAY SPD-";
      default: return "HOLD";
    }
  }

  static const char *fastActionName(int a) {
    switch (a) {
      case 0:  return "MULT HOLD";
      case 1:  return "MULT -0.20";
      case 2:  return "MULT -0.05";
      case 3:  return "MULT +0.05";
      case 4:  return "MULT +0.20";
      default: return "MULT HOLD";
    }
  }

private:
  float   qTable[SPEED_NUM_STATES][SPEED_NUM_ACTIONS];
  uint8_t visits[SPEED_NUM_STATES][SPEED_NUM_ACTIONS];
  float   fastQTable[SPEED_FAST_NUM_STATES][SPEED_FAST_NUM_ACTIONS];
  uint8_t fastVisits[SPEED_FAST_NUM_STATES][SPEED_FAST_NUM_ACTIONS];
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
    (void)countdownActive;
    (void)countdownElapsedMs;
    (void)countdownTotalMs;
    (void)digitFont;
    clearArea(screenBuf);

    drawPaddle(screenBuf, paddleDrawX, paddleY, paddleWidth);
    setPixel(screenBuf, ballX, ballY, true);
    if (((millis() / 450UL) & 1UL) == 0UL) {
      setPixel(screenBuf, 0, 0, true);
      setPixel(screenBuf, GAME_WIDTH - 1, 0, true);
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
  TinyNNAgent         rlAgent;
  MetaQLearningAgent  metaAgent;
  SpeedQLearningAgent speedAgent;
  GameRenderer        renderer;
  RunCatchTracker     scoreTracker;
  SplitScoreAnimator  scoreAnimator;

  GameEngine() {}

  void begin(int savedHighScore = 0) {
    input.begin();
    rlAgent.resetBrain();
    aiMode = AI_RL;
    autoPlay = true;
    highScore = (savedHighScore >= 0 && savedHighScore <= 65000) ? savedHighScore : 0;
    state = CLOCK_MODE;
    resetCurriculum();
    paddle.reset(config);
    spawnAllActiveBalls();
    score = 0;
    lastScore = 0;
    scoreTracker.resetAll();
    lastRoundWon = false;
    countdownActive = false;
    highScoreDirty = false;
    lastUpdateMs = millis();
  }

  GameState getState() const   { return state; }
  GameAIMode getAIMode() const { return aiMode; }
  bool isEnabled() const       { return state != CLOCK_MODE; }
  bool isAutoPlay() const      { return true; }
  int getScore() const         { return score; }
  int getRunCatches() const    { return scoreTracker.getRunCatches(); }
  int getHighScore() const     { return highScore; }
  int getLevel() const         { return level; }
  int getActiveBalls() const   { return activeBalls; }
  int getTargetCatches() const { return targetCatches; }
  float getLevelSpeed() const  { return levelSpeed; }
  float getSpeedScale() const  { return levelSpeed; }

  bool getSavedGameModeOn() const { return savedGameModeOn; }
  bool hasRestoredSave() const    { return restoredFromFlash; }

  // Build checksummed snapshot of Q-table + FULL autonomous AI state
  void exportSaveData(RLSaveData &out, bool gameModeCurrentlyOn) const {
    memset(&out, 0, sizeof(out));
    out.magic            = RL_SAVE_MAGIC;
    out.version          = RL_SAVE_VERSION;
    out.qCount           = (uint16_t)NN_TOTAL_WEIGHTS;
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
    out.best3BallSpeed   = best3BallSpeed;
    out.bestFitness      = bestFitness;

    out.episodes         = rlAgent.episodes;
    out.wins             = rlAgent.wins;
    out.totalCatches     = rlAgent.totalCatches;
    out.epsilon          = rlAgent.epsilon;
    out.avgReward        = rlAgent.avgReward;
    out.lastEpReward     = rlAgent.lastEpReward;
    rlAgent.exportWeights(out.nnWeights);
    out.nnTrainSteps     = rlAgent.trainSteps;
    metaAgent.exportQ(out.metaQTable);
    metaAgent.exportVisits(out.metaVisits);
    out.metaDecisions    = metaAgent.decisions;
    out.metaEpsilon      = metaAgent.epsilon;
    out.metaAvgReward    = metaAgent.avgReward;
    out.trayGear         = currentTrayGear;
    speedAgent.exportQ(out.speedQTable);
    speedAgent.exportVisits(out.speedVisits);
    out.speedDecisions   = speedAgent.decisions;
    out.speedEpsilon     = speedAgent.epsilon;
    out.speedAvgReward   = speedAgent.avgReward;
    speedAgent.exportFastQ(out.speedFastQTable);
    speedAgent.exportFastVisits(out.speedFastVisits);
    out.speedFastDecisions = speedAgent.fastDecisions;
    out.speedFastEpsilon   = speedAgent.fastEpsilon;
    out.speedFastAvgReward = speedAgent.fastAvgReward;
    for (int i = 0; i < GAME_MAX_BALLS; i++) {
      out.ballEp[i]        = ballEp[i];
      out.ballWins[i]      = ballWins[i];
      out.metaBallShare[i] = metaBallShare[i];
    }
    out.checksum = rlComputeChecksum((const uint8_t *)&out, sizeof(RLSaveData) - sizeof(uint32_t));
  }

  // Validate checksum & bounds before restoring; returns false if blank/corrupted
  bool importSaveData(const RLSaveData &in) {
    if (in.magic != RL_SAVE_MAGIC || in.version != RL_SAVE_VERSION || in.qCount != NN_TOTAL_WEIGHTS) {
      return false;
    }
    uint32_t expected = rlComputeChecksum((const uint8_t *)&in, sizeof(RLSaveData) - sizeof(uint32_t));
    if (in.checksum != expected) {
      return false;
    }

    savedGameModeOn = (in.gameModeOn != 0);
    aiMode = AI_RL;
    autoPlay = true;

    level = (in.level >= 1 && in.level <= 999999) ? in.level : 1;
    activeBalls = (in.activeBalls >= 1 && in.activeBalls <= GAME_MAX_BALLS) ? in.activeBalls : 1;
    consecutiveWins = in.consecutiveWins;
    targetCatches = (in.targetCatches >= 4 && in.targetCatches <= 9999) ? in.targetCatches : 8;
    levelSpeed = (isfinite(in.levelSpeed) && in.levelSpeed >= config.minSpeedScale && in.levelSpeed <= config.maxSpeedScale)
                   ? in.levelSpeed : 1.0f;

    setPaddleWidthSafe((in.paddleWidth >= 1 && in.paddleWidth <= (GAME_WIDTH - 1)) ? in.paddleWidth : recommendedTrayWidth(activeBalls));
    ensureBalancedTray();
    setGravitySafe((isfinite(in.gravity) && in.gravity >= 7.0f && in.gravity <= 16.0f) ? in.gravity : 9.81f);
    config.paddleMoveSpeed = (isfinite(in.paddleMoveSpeed) && in.paddleMoveSpeed >= 6.0f && in.paddleMoveSpeed <= 45.0f)
                               ? in.paddleMoveSpeed : 13.0f;
    aiReboundBlend       = clampF((float)in.reboundBlendPct / 100.0f, 0.0f, 1.0f);
    aiSteeringAuthority  = clampF((float)in.steeringAuthPct / 100.0f, 0.0f, 1.0f);
    aiDecisionIntervalMs = (in.decisionMs >= 12 && in.decisionMs <= 80) ? (unsigned long)in.decisionMs : RL_DECISION_INTERVAL_MS;

    rlAgent.alpha       = (isfinite(in.alpha) && in.alpha >= 0.0005f && in.alpha <= 0.05f) ? in.alpha : 0.008f;
    rlAgent.gamma       = (isfinite(in.gamma) && in.gamma >= 0.50f && in.gamma <= 0.99f) ? in.gamma : 0.90f;
    rlAgent.minEpsilon  = (isfinite(in.minEpsilon) && in.minEpsilon >= 0.01f && in.minEpsilon <= 0.30f) ? in.minEpsilon : 0.03f;
    rlAgent.decayFactor = (isfinite(in.decayFactor) && in.decayFactor >= 0.990f && in.decayFactor <= 0.99999f) ? in.decayFactor : 0.9997f;

    if (isfinite(in.initVelX) && in.initVelX >= 1.5f && in.initVelX <= 15.0f) config.initVelX = in.initVelX;
    if (isfinite(in.maxVelX)  && in.maxVelX  >= 3.0f && in.maxVelX  <= 25.0f) config.maxVelX  = in.maxVelX;
    if (isfinite(in.initVelY) && in.initVelY <= -5.0f && in.initVelY >= -20.0f) config.initVelY = in.initVelY;
    if (isfinite(in.minBounceVelY) && in.minBounceVelY >= 5.0f && in.minBounceVelY <= 20.0f) config.minBounceVelY = in.minBounceVelY;
    if (isfinite(in.maxBounceVelY) && in.maxBounceVelY >= config.minBounceVelY && in.maxBounceVelY <= 22.0f) config.maxBounceVelY = in.maxBounceVelY;
    if (isfinite(in.wallDamping) && in.wallDamping >= 0.90f && in.wallDamping <= 0.995f) config.wallDamping = in.wallDamping;
    if (isfinite(in.randomVariation) && in.randomVariation >= 0.0f && in.randomVariation <= 0.80f) config.randomVariation = in.randomVariation;
    if (isfinite(in.speedScalePerHit) && in.speedScalePerHit >= 0.0f && in.speedScalePerHit <= 0.15f) config.speedScalePerHit = in.speedScalePerHit;

    stagePlaySec     = (float)in.stagePlaySec;
    stageEpisodes    = in.stageEpisodes;
    maxAchievedSpeed = (isfinite(in.maxAchievedSpeed) && in.maxAchievedSpeed >= 0.25f) ? in.maxAchievedSpeed : levelSpeed;
    best3BallSpeed   = (isfinite(in.best3BallSpeed) && in.best3BallSpeed >= 0.0f) ? in.best3BallSpeed : 0.0f;
    bestFitness      = isfinite(in.bestFitness) ? in.bestFitness : 0.0f;
    currentFitness   = computeMetaFitness(0.0f, 0.0f);

    if (in.highScore > highScore && in.highScore <= 65000) {
      highScore = in.highScore;
    }

    rlAgent.episodes     = (in.episodes >= 0) ? in.episodes : 0;
    rlAgent.wins         = (in.wins >= 0) ? in.wins : 0;
    rlAgent.totalCatches = (in.totalCatches >= 0) ? in.totalCatches : 0;
    rlAgent.epsilon      = (isfinite(in.epsilon) && in.epsilon >= rlAgent.minEpsilon && in.epsilon <= 1.0f)
                             ? in.epsilon : 0.70f;
    rlAgent.avgReward    = isfinite(in.avgReward) ? in.avgReward : 0.0f;
    rlAgent.lastEpReward = isfinite(in.lastEpReward) ? in.lastEpReward : 0.0f;
    rlAgent.importWeights(in.nnWeights);
    rlAgent.trainSteps   = (in.nnTrainSteps >= 0) ? in.nnTrainSteps : 0;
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

    currentTrayGear = (isfinite(in.trayGear) && in.trayGear >= 0.35f && in.trayGear <= 2.80f)
                        ? in.trayGear : 1.0f;
    speedAgent.importQ(in.speedQTable);
    speedAgent.importVisits(in.speedVisits);
    speedAgent.decisions    = (in.speedDecisions >= 0) ? in.speedDecisions : 0;
    speedAgent.epsilon      = (isfinite(in.speedEpsilon) && in.speedEpsilon >= speedAgent.minEpsilon && in.speedEpsilon <= 1.0f)
                                ? in.speedEpsilon : 0.90f;
    speedAgent.avgReward    = isfinite(in.speedAvgReward) ? in.speedAvgReward : 0.0f;
    speedAgent.hasPrev      = false;
    speedAgent.importFastQ(in.speedFastQTable);
    speedAgent.importFastVisits(in.speedFastVisits);
    speedAgent.fastDecisions = (in.speedFastDecisions >= 0) ? in.speedFastDecisions : 0;
    speedAgent.fastEpsilon   = (isfinite(in.speedFastEpsilon) && in.speedFastEpsilon >= speedAgent.fastMinEpsilon && in.speedFastEpsilon <= 1.0f)
                                 ? in.speedFastEpsilon : 0.85f;
    speedAgent.fastAvgReward = isfinite(in.speedFastAvgReward) ? in.speedFastAvgReward : 0.0f;
    speedAgent.resetFastEpisode();
    for (int i = 0; i < GAME_MAX_BALLS; i++) {
      ballEp[i]        = in.ballEp[i];
      ballWins[i]      = (in.ballWins[i] <= in.ballEp[i]) ? in.ballWins[i] : in.ballEp[i];
      metaBallShare[i] = (isfinite(in.metaBallShare[i]) && in.metaBallShare[i] >= 0.0f && in.metaBallShare[i] <= 1.0f)
                           ? in.metaBallShare[i]
                           : ((i == 0) ? 0.34f : 0.33f);
    }
    speedWindowCount        = 0;
    speedWindowWins         = 0;
    speedWindowRatioSum     = 0.0f;
    lastSpeedAction         = 0;
    lastSpeedFastAction     = 0;
    lastSpeedFastPenalty    = 0.0f;
    lastInvalidSpeedPenalty = 0.0f;

    spawnAllActiveBalls();
    saveDirty = false;
    saveForceNow = false;
    episodesSinceSave = 0;
    restoredFromFlash = true;
    return true;
  }

  // Ensure SPIFFS filesystem is mounted once (safe to call repeatedly)
  bool ensureSPIFFS() {
#if defined(ESP32)
    if (spiffsMounted) return true;
    if (!SPIFFS.begin(true)) {
      Serial.println("[RL] SPIFFS mount FAILED!");
      return false;
    }
    spiffsMounted = true;
    return true;
#else
    return false;
#endif
  }

  // Load saved RL brain + stage from ESP32 SPIFFS (1.4 MB, exact float Q-tables!)
  // Heap-allocated so RLSaveData (~8 KB) never overflows ESP32-C3's 8 KB loopTask stack
  bool loadFromFlash() {
#if defined(ESP32)
    if (!ensureSPIFFS()) return false;
    if (!SPIFFS.exists(RL_SAVE_FILE)) {
      Serial.println("[RL] No SPIFFS save file yet.");
      return false;
    }
    File f = SPIFFS.open(RL_SAVE_FILE, "r");
    if (!f) {
      Serial.println("[RL] Failed to open save file for reading.");
      return false;
    }
    size_t fsize = f.size();
    if (fsize == sizeof(RLSaveData)) {
      RLSaveData *snap = (RLSaveData *)malloc(sizeof(RLSaveData));
      if (!snap) {
        Serial.println("[RL] malloc FAILED during loadFromFlash!");
        f.close();
        return false;
      }
      size_t readLen = f.read((uint8_t *)snap, sizeof(RLSaveData));
      f.close();
      bool ok = (readLen == sizeof(RLSaveData)) ? importSaveData(*snap) : false;
      free(snap);
      if (!ok) {
        Serial.println("[RL] Save checksum/version invalid; ignoring old save.");
      }
      return ok;
    }

    // Seamless migration from legacy V11 saves (preserves all trained AI state!)
    if (fsize == sizeof(RLSaveDataV11)) {
      RLSaveDataV11 *oldSnap = (RLSaveDataV11 *)malloc(sizeof(RLSaveDataV11));
      if (!oldSnap) {
        Serial.println("[RL] malloc FAILED during V11 migration!");
        f.close();
        return false;
      }
      size_t readLen = f.read((uint8_t *)oldSnap, sizeof(RLSaveDataV11));
      f.close();
      uint32_t expectedOld = rlComputeChecksum((const uint8_t *)oldSnap, sizeof(RLSaveDataV11) - sizeof(uint32_t));
      bool oldValid = (readLen == sizeof(RLSaveDataV11)) &&
                      (oldSnap->magic == RL_SAVE_MAGIC) &&
                      (oldSnap->version == RL_SAVE_VERSION_V11) &&
                      (oldSnap->qCount == NN_TOTAL_WEIGHTS) &&
                      (oldSnap->checksum == expectedOld);
      bool ok = false;
      if (oldValid) {
        RLSaveData *snap = (RLSaveData *)calloc(1, sizeof(RLSaveData));
        if (snap) {
          memcpy(snap, oldSnap, sizeof(RLSaveDataV11) - sizeof(uint32_t));
          snap->version = RL_SAVE_VERSION;
          snap->metaBallShare[0] = 0.34f;
          snap->metaBallShare[1] = 0.33f;
          snap->metaBallShare[2] = 0.33f;
          snap->checksum = rlComputeChecksum((const uint8_t *)snap, sizeof(RLSaveData) - sizeof(uint32_t));
          ok = importSaveData(*snap);
          free(snap);
        }
      }
      free(oldSnap);
      if (ok) {
        Serial.println("[RL] Migrated SPIFFS save V11 -> V12 (brain preserved; per-ball WR now persisted).");
        saveToFlash(savedGameModeOn);
      } else {
        Serial.println("[RL] Legacy V11 save checksum/version invalid; ignoring old save.");
      }
      return ok;
    }

    Serial.print("[RL] Save size mismatch: got ");
    Serial.print((int)fsize);
    Serial.print(", expected ");
    Serial.print((int)sizeof(RLSaveData));
    Serial.print(" (or V11 ");
    Serial.print((int)sizeof(RLSaveDataV11));
    Serial.println(")");
    f.close();
    return false;
#else
    return false;
#endif
  }

  // Save RL brain + stage atomically to SPIFFS (/rlgame.tmp -> /rlgame.bin)
  // Heap-allocated so RLSaveData (~8 KB) never overflows ESP32-C3's 8 KB loopTask stack
  bool saveToFlash(bool gameModeCurrentlyOn) {
#if defined(ESP32)
    if (!ensureSPIFFS()) return false;
    RLSaveData *snap = (RLSaveData *)malloc(sizeof(RLSaveData));
    if (!snap) {
      Serial.println("[RL] malloc FAILED during saveToFlash!");
      return false;
    }
    exportSaveData(*snap, gameModeCurrentlyOn);

    File f = SPIFFS.open(RL_SAVE_TMP_FILE, "w");
    if (!f) {
      Serial.println("[RL] SPIFFS open temp file FAILED!");
      free(snap);
      return false;
    }
    size_t written = f.write((const uint8_t *)snap, sizeof(RLSaveData));
    f.flush();
    f.close();
    free(snap);

    if (written != sizeof(RLSaveData)) {
      Serial.print("[RL] SPIFFS write short: ");
      Serial.print((int)written);
      Serial.print("/");
      Serial.println((int)sizeof(RLSaveData));
      SPIFFS.remove(RL_SAVE_TMP_FILE);
      return false;
    }

    SPIFFS.remove(RL_SAVE_FILE);
    if (!SPIFFS.rename(RL_SAVE_TMP_FILE, RL_SAVE_FILE)) {
      Serial.println("[RL] SPIFFS rename FAILED!");
      return false;
    }

    saveDirty = false;
    saveForceNow = false;
    episodesSinceSave = 0;
    lastSaveMs = millis();
    Serial.print("[RL] Saved brain to SPIFFS (");
    Serial.print((int)written);
    Serial.print(" B, ep=");
    Serial.print(rlAgent.episodes);
    Serial.print(", game=");
    Serial.print(gameModeCurrentlyOn ? "ON" : "OFF");
    Serial.println(")");
    return true;
#else
    (void)gameModeCurrentlyOn;
    saveDirty = false;
    saveForceNow = false;
    episodesSinceSave = 0;
    lastSaveMs = millis();
    return true;
#endif
  }

  // Wear-safe throttling: save only when forced OR every RL_SAVE_INTERVAL_MS (90s)
  bool consumeSaveRequest(unsigned long nowMs) {
    if (!saveDirty) return false;
    if (saveForceNow) return true;
    if ((nowMs - lastSaveMs) >= RL_SAVE_INTERVAL_MS) return true;
    return false;
  }

  void markSaveDirty(bool immediate = false) {
    saveDirty = true;
    if (immediate) saveForceNow = true;
  }

  void setAIMode(GameAIMode mode) {
    (void)mode;
    aiMode = AI_RL;
    autoPlay = true;
    input.reset();
    rlAgent.resetEpisode();
    markSaveDirty(true);
    if (state == GAME_READY && !countdownActive) {
      beginCountdown(millis());
    }
  }

  void setAutoPlay(bool enable) {
    (void)enable;
    setAIMode(AI_RL);
  }

  // Time limits & forced episode gates COMPLETELY REMOVED!
  // Kept strictly as zero-returning stubs for NTP_clock_2.0.ino JSON compatibility.
  // AI decides progression freely to achieve 3-ball balancing at MAXIMUM speed.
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
    if (ballsCount == 2) return 4;
    return 5; // 3 balls -> min 5 LEDs
  }

  int recommendedTrayWidth(int ballsCount) const {
    if (ballsCount <= 1) return 3;
    if (ballsCount == 2) return 5;
    return 6; // 3 balls -> 6 LEDs
  }

  int maxBalancedTrayWidth(int ballsCount) const {
    if (ballsCount <= 1) return 3;
    if (ballsCount == 2) return 5;
    return 6; // 3 balls -> max 6 LEDs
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
    best3BallSpeed = 0.0f;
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
    metaBallShare[0]     = 0.34f;
    metaBallShare[1]     = 0.33f;
    metaBallShare[2]     = 0.33f;
    for (int i = 0; i < GAME_MAX_BALLS; i++) {
      ballEp[i]   = 0;
      ballWins[i] = 0;
    }
    speedWindowCount     = 0;
    speedWindowWins      = 0;
    speedWindowRatioSum  = 0.0f;
    lastSpeedAction      = 0;
    lastSpeedFastAction  = 0;
    lastSpeedFastPenalty = 0.0f;
    lastSpeedDecisionMs  = 0;
    lastInvalidSpeedPenalty = 0.0f;

    setPaddleWidthSafe(recommendedTrayWidth(1));
    setGravitySafe(defaults.gravity);
    rlAgent.alpha       = 0.008f;
    rlAgent.gamma       = 0.90f;
    rlAgent.minEpsilon  = 0.03f;
    rlAgent.decayFactor = 0.9997f;
    metaAgent.reset();
    speedAgent.reset();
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
    highScore = 0;
    highScoreDirty = true; // Persist reset to EEPROM so reboot won't restore old high score
    lastScore = 0;
    scoreTracker.resetAll();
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

    GameAIMode savedMode = AI_RL;

    for (int ep = 0; ep < episodeCount; ep++) {
      BallPhysics simBalls[GAME_MAX_BALLS];
      PaddleController simPaddle;
      simPaddle.reset(config);
      spawnBallsInto(simBalls, activeBalls, levelSpeed, simPaddle.getCenterX());
      rlAgent.resetEpisode();
      speedAgent.resetFastEpisode();

      int epScore = 0;
      bool won = false;
      bool lost = false;
      int rlAction = 2;
      float wallDt = 0.02f;
      float simDt = wallDt * levelSpeed;
      int decisionEvery = (int)roundf(((float)aiDecisionIntervalMs / 1000.0f) / wallDt);
      if (decisionEvery < 1) decisionEvery = 1;
      if (decisionEvery > 6) decisionEvery = 6;
      int stepsRun = 0;
      int nnTick = 0;

      for (int step = 0; step < 3000; step++) {
        stepsRun = step + 1;
        float stateVec[NN_IN_DIM];
        int urgentIdx = 0;
        float lx1 = simPaddle.getCenterX(), lx2 = lx1;
        bool has2 = false;
        TinyNNAgent::encodeState(simBalls, activeBalls, config, simPaddle.getCenterX(),
                                 stateVec, urgentIdx, lx1, lx2, has2);
        const BallPhysics &ub = simBalls[urgentIdx];

        if ((step % decisionEvery) == 0) {
          if (rlAgent.hasPrev) {
            float r = has2 ? ((16.0f - fabsf(simPaddle.getCenterX() - lx2)) * 0.03f) : 0.0f;
            rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, r, stateVec, false);
          }

          rlAction = rlAgent.chooseAction(stateVec, rlAgent.isExamEpisode());
          rlAgent.hasPrev = true;
          memcpy(rlAgent.prevState, stateVec, sizeof(stateVec));
          rlAgent.prevAction = rlAction;
          nnTick++;
          if ((nnTick % 4) == 0) rlAgent.trainMiniBatch(4);
        }

        // Agent 3 fast loop: every 20ms step tunes speed mult (currentTrayGear)
        float aimX = TinyNNAgent::actionToAimX(rlAction, lx1, config);
        updateSpeedMult20ms(ub, simPaddle.getCenterX(), aimX);

        // Move paddle smoothly toward NN's chosen safe catch edge within Agent 3 speed limit
        float prevPaddleX = simPaddle.paddleX;
        applyAimToPaddleSmooth(simPaddle, aimX, simDt, 1.0f);
        float paddleVx = (simDt > 1e-6f) ? ((simPaddle.paddleX - prevPaddleX) / simDt) : 0.0f;

        int hitCount = 0;
        bool anyMiss = false;
        BallPhysics::stepWorld(simBalls, activeBalls, simDt, config,
                               simPaddle.paddleX, paddleVx, levelSpeed,
                               hitCount, anyMiss);

        if (hitCount > 0) {
          epScore += hitCount;
          rlAgent.totalCatches += hitCount;
          if (epScore > highScore) {
            highScore = epScore;
            highScoreDirty = true;
          }
          if (rlAgent.hasPrev) {
            float nsVec[NN_IN_DIM];
            int pUrg = 0;
            float plx1 = simPaddle.getCenterX(), plx2 = plx1;
            bool pHas2 = false;
            TinyNNAgent::encodeState(simBalls, activeBalls, config, simPaddle.getCenterX(),
                                     nsVec, pUrg, plx1, plx2, pHas2);
            float rw = 2.0f * (float)hitCount + ((hitCount >= 2) ? 3.0f : 0.0f);
            rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, rw, nsVec, (epScore >= targetCatches));
            memcpy(rlAgent.prevState, nsVec, sizeof(nsVec));
            if (speedAgent.fastHasPrev) {
              const BallPhysics &pb = simBalls[pUrg];
              float postAim = TinyNNAgent::actionToAimX(rlAction, plx1, config);
              int sNs = speedAgent.encodeFastState(fabsf(postAim - simPaddle.getCenterX()),
                                                   pb.ballY, pb.velocityY, currentTrayGear, levelSpeed);
              speedAgent.learnFast(speedAgent.fastPrevState, speedAgent.fastPrevAction, 4.0f * (float)hitCount, sNs, false);
              speedAgent.fastPrevState = sNs;
              speedAgent.fastPrevAbsDx = fabsf(postAim - simPaddle.getCenterX());
            }
          }
          if (epScore >= targetCatches) {
            won = true;
            break;
          }
        }

        if (anyMiss) {
          if (rlAgent.hasPrev) {
            rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, -8.0f, rlAgent.prevState, true);
          }
          if (speedAgent.fastHasPrev) {
            speedAgent.learnFast(speedAgent.fastPrevState, speedAgent.fastPrevAction, -5.0f, speedAgent.fastPrevState, true);
          }
          lost = true;
          break;
        }
      }

      rlAgent.trainMiniBatch(4);

      stagePlaySec += (float)stepsRun * wallDt;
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
        renderCurrentState(screenBuf, stateEnterMs);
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

    float prevPaddleX = paddle.paddleX;
    float simDt = dt * levelSpeed;

    if (state == GAME_PLAYING) {
      updatePaddleRL(dt, nowMs);
    }

    float paddleVelX = (simDt > 1e-6f) ? ((paddle.paddleX - prevPaddleX) / simDt) : 0.0f;
    lastPaddleVelX = paddleVelX;

    switch (state) {
      case GAME_READY:
        balls[0].hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
        for (int b = 1; b < GAME_MAX_BALLS; b++) balls[b].active = false;
        if (countdownActive && (nowMs - stateEnterMs >= config.countdownMs)) {
          state = GAME_PLAYING;
          stateEnterMs = nowMs;
          lastDecisionMs = 0;
          lastSpeedDecisionMs = 0;
          score = 0;
          lastRoundWon = false;
          countdownActive = false;
          rlAgent.resetEpisode();
          speedAgent.resetFastEpisode();
          spawnAllActiveBalls();
        }
        break;

      case GAME_PLAYING: {
        if (aiMode == AI_RL) {
          stagePlaySec += dt; // Advance real wall-clock training timer!
        }
        int hitCount = 0;
        bool anyMiss = false;

        BallPhysics::stepWorld(balls, activeBalls, simDt, config,
                               paddle.paddleX, paddleVelX, levelSpeed,
                               hitCount, anyMiss);

        if (hitCount > 0) {
          score += hitCount;
          scoreTracker.onCatch(hitCount);
          lastScore = scoreTracker.getRunCatches();
          lastHitAnimMs = nowMs;
          pickNextAiAimOffset();
          if (aiMode == AI_RL) {
            rlAgent.totalCatches += hitCount;
            float nsVec[NN_IN_DIM];
            int postIdx = 0;
            float plx1 = paddle.getCenterX(), plx2 = plx1;
            bool pHas2 = false;
            TinyNNAgent::encodeState(balls, activeBalls, config, paddle.getCenterX(),
                                     nsVec, postIdx, plx1, plx2, pHas2);
            const BallPhysics &pb = balls[postIdx];
            if (rlAgent.hasPrev) {
              float rw = 2.0f * (float)hitCount + ((hitCount >= 2) ? 3.0f : 0.0f);
              rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, rw, nsVec, (score >= targetCatches));
              memcpy(rlAgent.prevState, nsVec, sizeof(nsVec));
            }
            if (speedAgent.fastHasPrev) {
              float postAim = TinyNNAgent::actionToAimX(currentRlAction, plx1, config);
              int sNs = speedAgent.encodeFastState(fabsf(postAim - paddle.getCenterX()),
                                                   pb.ballY, pb.velocityY, currentTrayGear, levelSpeed);
              speedAgent.learnFast(speedAgent.fastPrevState, speedAgent.fastPrevAction, 4.0f * (float)hitCount, sNs, false);
              speedAgent.fastPrevState = sNs;
              speedAgent.fastPrevAbsDx = fabsf(postAim - paddle.getCenterX());
            }
          }
          if (scoreTracker.getRunCatches() > highScore) {
            highScore = scoreTracker.getRunCatches();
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
            lastSpeedDecisionMs = 0;
            speedAgent.resetFastEpisode();
            break; // Never also process a simultaneous miss after winning the round!
          }
        }

        if (anyMiss) {
          scoreTracker.onRunEnd();
          lastScore = scoreTracker.getLastRunCatches();
          lastRoundWon = false;
          if (aiMode == AI_RL) {
            if (rlAgent.hasPrev) {
              rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, -8.0f, rlAgent.prevState, true);
              rlAgent.trainMiniBatch(4);
            }
            if (speedAgent.fastHasPrev) {
              speedAgent.learnFast(speedAgent.fastPrevState, speedAgent.fastPrevAction, -5.0f, speedAgent.fastPrevState, true);
            }
            speedAgent.resetFastEpisode();
            onEpisodeFinished(false, score);
          }
          state = GAME_OVER;
          stateEnterMs = nowMs;
        }
        break;
      }

      case GAME_OVER: {
        unsigned long animDurMs = scoreAnimator.getTotalDurationMs(scoreTracker.getLastRunCatches());
        if (autoPlay && (nowMs - stateEnterMs >= animDurMs)) {
          state = GAME_RESTART;
          stateEnterMs = nowMs;
        }
        break;
      }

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
    if (isfinite(newGravity) && newGravity >= 4.0f && newGravity <= 24.0f) {
      config.gravity = newGravity;
      for (int b = 0; b < GAME_MAX_BALLS; b++) balls[b].setGravity(newGravity);
    }
    if (isfinite(newBaseSpeed) && newBaseSpeed >= 1.0f && newBaseSpeed <= 15.0f) {
      config.initVelX = newBaseSpeed;
      config.maxVelX = newBaseSpeed * 2.15f;
    }
    if (isfinite(newPaddleSpeed) && newPaddleSpeed >= 6.0f && newPaddleSpeed <= 45.0f) {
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
    float effTraySpeed = config.paddleMoveSpeed * levelSpeed * currentTrayGear;
    const char *actionLabel = TinyNNAgent::actionName(currentRlAction);

    String json;
    json.reserve(1536);
    json += "{";
    json += "\"enabled\":" + String(isEnabled() ? "true" : "false") + ",";
    json += "\"autoPlay\":" + String(autoPlay ? "true" : "false") + ",";
    json += "\"fullAI\":true,";
    json += "\"pureRL\":true,";
    json += "\"nnMode\":true,";
    json += "\"nnParams\":" + String((int)NN_TOTAL_WEIGHTS) + ",";
    json += "\"nnSteps\":" + String((long)rlAgent.trainSteps) + ",";
    json += "\"nnReplay\":" + String(rlAgent.getReplaySize()) + ",";
    json += "\"nnReplayCap\":" + String((int)NN_REPLAY_CAP) + ",";
    json += "\"nnLoss\":" + String(rlAgent.avgLoss, 3) + ",";
    json += "\"examMode\":" + String(rlAgent.isExamEpisode() ? "true" : "false") + ",";
    json += "\"timeLimit\":false,";
    json += "\"goal3Balls\":" + String(activeBalls >= GAME_MAX_BALLS ? "true" : "false") + ",";
    json += "\"aiMode\":\"" + String(gameAIModeToString(aiMode)) + "\",";
    json += "\"buckets\":" + String(bucketsEnabled ? "true" : "false") + ",";
    json += "\"state\":\"" + String(gameStateToString(state)) + "\",";
    json += "\"countdown\":" + String(countdownActive ? "true" : "false") + ",";
    json += "\"score\":" + String(score) + ",";
    json += "\"totalRun\":" + String(scoreTracker.getRunCatches()) + ",";
    json += "\"lastScore\":" + String(lastScore) + ",";
    json += "\"target\":" + String(targetCatches) + ",";
    json += "\"best\":" + String(highScore) + ",";
    json += "\"level\":" + String(level) + ",";
    json += "\"balls\":" + String(activeBalls) + ",";
    json += "\"winsReq\":" + String(winsToLevelUp) + ",";
    json += "\"winStreak\":" + String(consecutiveWins) + ",";
    json += "\"speed\":" + String(levelSpeed, 2) + ",";
    json += "\"maxSpeed\":" + String(maxAchievedSpeed, 2) + ",";
    json += "\"best3Spd\":" + String(best3BallSpeed, 2) + ",";
    json += "\"fitness\":" + String(currentFitness, 1) + ",";
    json += "\"gravity\":" + String(config.gravity, 2) + ",";
    json += "\"baseSpeed\":" + String(config.initVelX, 1) + ",";
    json += "\"initVy\":" + String(config.initVelY, 1) + ",";
    json += "\"wallDamp\":" + String(config.wallDamping, 3) + ",";
    json += "\"paddleRest\":" + String(config.paddleRestitution, 2) + ",";
    json += "\"ballRest\":" + String(config.ballRestitution, 2) + ",";
    json += "\"paddleFric\":" + String(config.paddleFriction, 2) + ",";
    json += "\"wallFric\":" + String(config.wallFriction, 2) + ",";
    json += "\"paddleVx\":" + String(lastPaddleVelX, 1) + ",";
    json += "\"ballVx\":" + String(balls[0].velocityX, 2) + ",";
    json += "\"ballVy\":" + String(balls[0].velocityY, 2) + ",";
    json += "\"ballOmega\":" + String(balls[0].omega, 1) + ",";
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
    int wr1B = (ballEp[0] > 0) ? (int)((ballWins[0] * 100ULL) / ballEp[0]) : 0;
    int wr2B = (ballEp[1] > 0) ? (int)((ballWins[1] * 100ULL) / ballEp[1]) : 0;
    int wr3B = (ballEp[2] > 0) ? (int)((ballWins[2] * 100ULL) / ballEp[2]) : 0;
    json += "\"wr1B\":" + String(wr1B) + ",";
    json += "\"wr2B\":" + String(wr2B) + ",";
    json += "\"wr3B\":" + String(wr3B) + ",";
    json += "\"ep1B\":" + String((unsigned long)ballEp[0]) + ",";
    json += "\"ep2B\":" + String((unsigned long)ballEp[1]) + ",";
    json += "\"ep3B\":" + String((unsigned long)ballEp[2]) + ",";
    json += "\"eps\":" + String(rlAgent.epsilon, 3) + ",";
    json += "\"knowledge\":" + String(rlAgent.getKnowledgePercent()) + ",";
    json += "\"coverage\":" + String(rlAgent.getCoveragePercent()) + ",";
    json += "\"uniformity\":" + String(rlAgent.getUniformityPercent()) + ",";
    json += "\"metaEp\":" + String(metaAgent.decisions) + ",";
    json += "\"metaEps\":" + String(metaAgent.epsilon, 3) + ",";
    json += "\"metaCov\":" + String(metaAgent.getCoveragePercent()) + ",";
    json += "\"metaAvgR\":" + String(metaAgent.avgReward, 1) + ",";
    json += "\"metaAct\":\"" + String(MetaQLearningAgent::actionName(lastMetaAction)) + "\",";
    json += "\"spdEp\":" + String(speedAgent.decisions) + ",";
    json += "\"spdEps\":" + String(speedAgent.epsilon, 3) + ",";
    json += "\"spdCov\":" + String(speedAgent.getCoveragePercent()) + ",";
    json += "\"spdAvgR\":" + String(speedAgent.avgReward, 1) + ",";
    json += "\"spdAct\":\"" + String(SpeedQLearningAgent::actionName(lastSpeedAction)) + "\",";
    json += "\"spdFastEp\":" + String(speedAgent.fastDecisions) + ",";
    json += "\"spdFastEps\":" + String(speedAgent.fastEpsilon, 3) + ",";
    json += "\"spdFastCov\":" + String(speedAgent.getFastCoveragePercent()) + ",";
    json += "\"spdFastAvgR\":" + String(speedAgent.fastAvgReward, 2) + ",";
    json += "\"spdFastAct\":\"" + String(SpeedQLearningAgent::fastActionName(lastSpeedFastAction)) + "\",";
    json += "\"spdMs\":" + String((int)SPEED_DECISION_INTERVAL_MS) + ",";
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

  void getWinRates(int &wrAll, int &wr1, int &wr2, int &wr3) const {
    wrAll = (rlAgent.episodes > 0) ? ((rlAgent.wins * 100) / rlAgent.episodes) : 0;
    wr1 = (ballEp[0] > 0) ? (int)((ballWins[0] * 100ULL) / ballEp[0]) : 0;
    wr2 = (ballEp[1] > 0) ? (int)((ballWins[1] * 100ULL) / ballEp[1]) : 0;
    wr3 = (ballEp[2] > 0) ? (int)((ballWins[2] * 100ULL) / ballEp[2]) : 0;
  }

  // Compact payload containing ONLY the dynamic metrics plotted on the timeline charts (~350 B vs ~2 KB)
  String getDynamicSnapshotJson() const {
    int winPct = 0, wr1B = 0, wr2B = 0, wr3B = 0;
    getWinRates(winPct, wr1B, wr2B, wr3B);

    String json;
    json.reserve(420);
    json += "{";
    json += "\"best\":" + String(highScore) + ",";
    json += "\"level\":" + String(level) + ",";
    json += "\"totalRun\":" + String(scoreTracker.getRunCatches()) + ",";
    json += "\"score\":" + String(score) + ",";
    json += "\"winRate\":" + String(winPct) + ",";
    json += "\"wr1B\":" + String(wr1B) + ",";
    json += "\"wr2B\":" + String(wr2B) + ",";
    json += "\"wr3B\":" + String(wr3B) + ",";
    json += "\"fitness\":" + String(currentFitness, 1) + ",";
    json += "\"avgR\":" + String(rlAgent.avgReward, 1) + ",";
    json += "\"lastEpR\":" + String(rlAgent.lastEpReward, 1) + ",";
    json += "\"knowledge\":" + String(rlAgent.getKnowledgePercent()) + ",";
    json += "\"coverage\":" + String(rlAgent.getCoveragePercent()) + ",";
    json += "\"uniformity\":" + String(rlAgent.getUniformityPercent()) + ",";
    json += "\"speed\":" + String(levelSpeed, 2) + ",";
    json += "\"trayGear\":" + String(currentTrayGear, 2) + ",";
    json += "\"maxSpeed\":" + String(maxAchievedSpeed, 2) + ",";
    json += "\"best3Spd\":" + String(best3BallSpeed, 2) + ",";
    json += "\"eps\":" + String(rlAgent.epsilon, 3) + ",";
    json += "\"metaEps\":" + String(metaAgent.epsilon, 3) + ",";
    json += "\"spdEps\":" + String(speedAgent.epsilon, 3) + ",";
    json += "\"nnLoss\":" + String(rlAgent.avgLoss, 3) + ",";
    json += "\"ep\":" + String(rlAgent.episodes);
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

  // Meta-AI control parameters (ALL freely tuned by the AI to reach 3 balls @ max speed!)
  unsigned long aiDecisionIntervalMs = RL_DECISION_INTERVAL_MS; // 12..80ms reaction cadence (Meta-RL tuned)
  float         aiReboundBlend       = 0.0f;                    // 0% predictive lookahead in pure RL
  float         aiSteeringAuthority  = 0.0f;                    // 0% predictive steering in pure RL
  float         maxAchievedSpeed     = 1.0f;                    // Record sustainable speed
  float         best3BallSpeed       = 0.0f;                    // Record sustainable 3-ball speed
  float         currentFitness       = 0.0f;
  float         bestFitness          = 0.0f;
  int           episodesAtConfig     = 0;
  float         bestRatioInConfig    = 0.0f;
  int           episodesSinceWin     = 0;
  int           recoverStep          = 0;
  float         lastWinSpeed         = 1.0f;
  float         lastWinGravity       = 9.81f;
  float         lastWinInitVelX      = 4.2f;
  int           lastWinTrayW         = 3;

  // Meta-RL decision window state (Agent 2: balls, tray width, gravity, arc, RL tune)
  int           metaWindowCount        = 0;
  int           metaWindowWins         = 0;
  float         metaWindowRatioSum     = 0.0f;
  int           lastMetaAction         = 0;
  float         lastInvalidMetaPenalty = 0.0f;
  float         metaBallShare[GAME_MAX_BALLS] = {0.34f, 0.33f, 0.33f}; // EMA share for 1/2/3 balls
  uint32_t      ballEp[GAME_MAX_BALLS]        = {0, 0, 0};             // Episodes played per ball count
  uint32_t      ballWins[GAME_MAX_BALLS]      = {0, 0, 0};             // Wins per ball count

  // Speed-RL decision window state (Agent 3: 20ms fast speed mult + 3-ep macro game/tray speed)
  int           speedWindowCount        = 0;
  int           speedWindowWins         = 0;
  float         speedWindowRatioSum     = 0.0f;
  int           lastSpeedAction         = 0;
  int           lastSpeedFastAction     = 0;
  float         lastSpeedFastPenalty    = 0.0f;
  unsigned long lastSpeedDecisionMs     = 0;
  float         lastInvalidSpeedPenalty = 0.0f;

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
  const char *aiDecision                   = "CLIMB->3B";

  int   currentRlAction     = 2;
  int   nnDecisionCounter   = 0;
  float lastAimX            = 6.5f;
  int   lastUrgentIdx       = 0;
  int   lastReboundBlendPct = 0;
  int   upLeverStep         = 0; // Rotates speed / physics / tray / RL refinements at 3 balls
  float currentTrayGear     = 1.0f; // Continuous AI tray speed multiplier
  float lastPaddleVelX      = 0.0f; // Live paddle velocity (cols/sim-s) for telemetry
  float aiAimOffset         = 0.0f;
  float aiTargetX           = 6.5f;

  static float clampF(float v, float lo, float hi) {
    if (!isfinite(v)) return lo;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
  }

  // Objective function driving the AI:
  //   #1 priority: 3 balls balancing
  //   #2 priority: MAXIMUM sustainable speed
  //   #3 priority: tight balanced tray & high catch reliability
  float computeObjectiveFitness(float winRate, float avgRatio) const {
    return (float)activeBalls * 120.0f
         + levelSpeed * 45.0f
         + (config.gravity / 9.81f) * 8.0f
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

  // Flash persistence state (SPIFFS, wear-safe 90s throttling)
  bool          spiffsMounted     = false;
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
    const float minSepSq = (2.1f * config.ballRadius) * (2.1f * config.ballRadius);

    for (int i = 0; i < count; i++) {
      // Stagger spawn height band & initial vertical velocity so balls arrive one after another
      float bandMinY = 0.8f;
      float bandMaxY = (float)config.paddleY - 2.2f;
      float bandMinVy = -8.5f;
      float bandMaxVy = 1.5f;
      if (count == 2) {
        if (i == 0) { bandMinY = 2.6f; bandMaxY = 4.6f; bandMinVy = -2.0f; bandMaxVy = 1.5f; }
        else        { bandMinY = 0.8f; bandMaxY = 2.4f; bandMinVy = -8.0f; bandMaxVy = -3.5f; }
      } else if (count >= 3) {
        if (i == 0)      { bandMinY = 3.2f; bandMaxY = 4.6f; bandMinVy = -1.5f; bandMaxVy = 1.5f; }
        else if (i == 1) { bandMinY = 1.8f; bandMaxY = 3.2f; bandMinVy = -5.5f; bandMaxVy = -2.5f; }
        else             { bandMinY = 0.8f; bandMaxY = 2.0f; bandMinVy = -9.0f; bandMaxVy = -5.5f; }
      }

      float startX = minX;
      float startY = bandMinY;
      // Pick random (x, y) within this ball's staggered band; retry to avoid sphere overlap
      for (int attempt = 0; attempt < 16; attempt++) {
        startX = minX + ((float)random(0, 1001) / 1000.0f) * (maxX - minX);
        startY = bandMinY + ((float)random(0, 1001) / 1000.0f) * (bandMaxY - bandMinY);
        bool overlap = false;
        for (int j = 0; j < i; j++) {
          float dx = startX - arr[j].ballX;
          float dy = startY - arr[j].ballY;
          if ((dx * dx + dy * dy) < minSepSq) { overlap = true; break; }
        }
        if (!overlap) break;
      }

      float dir = (random(0, 2) == 0) ? -1.0f : 1.0f;
      arr[i].reset(config, startX, startY, spdMult, dir);

      // Vary initial physical launch velocity only (zero scaling by gravity or speed mult!)
      float vxMult = 0.75f + ((float)random(0, 501) / 1000.0f);
      arr[i].velocityX = dir * config.initVelX * vxMult;
      arr[i].velocityY = bandMinVy + ((float)random(0, 1001) / 1000.0f) * (bandMaxVy - bandMinVy);
      arr[i].omega = 0.0f;
    }
  }

  void spawnAllActiveBalls() {
    spawnBallsInto(balls, activeBalls, levelSpeed, paddle.getCenterX());
  }

  // Raw observable urgency selector (ZERO physics simulation, ZERO landing-X prediction!):
  // Ranks falling balls by simple rough time-to-bottom (distY / vy), falling balls before rising.
  int selectUrgentBallRaw(const BallPhysics *arr, int count, float paddleCenterX) const {
    int bestIdx = 0;
    float bestRisk = 9999.0f;
    const float contactY = (float)config.paddleY - 0.5f - config.ballRadius;
    for (int i = 0; i < count; i++) {
      if (!arr[i].active) continue;
      float distY = contactY - arr[i].ballY;
      if (distY < 0.0f) distY = 0.0f;
      float tieX = fabsf(arr[i].ballX - paddleCenterX) * 0.04f;
      float risk;
      if (arr[i].velocityY > 0.2f) {
        // Rough linear time left: distance / downward speed
        risk = (distY / arr[i].velocityY) + tieX;
      } else {
        // Rising or hovering balls come after falling balls; prefer lower & slower-rising
        risk = 10.0f + distY + (-arr[i].velocityY) * 0.25f + tieX;
      }
      if (risk < bestRisk) {
        bestRisk = risk;
        bestIdx = i;
      }
    }
    return bestIdx;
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

  // Smooth target-seeking tray movement strictly obeying Agent 3 speed limit (zero overshoot)
  void applyAimToPaddleSmooth(PaddleController &p, float aimCenterX, float dt, float spdMult) {
    float totalMult = spdMult * currentTrayGear;
    float maxLeft = (float)(config.arenaWidth - config.paddleWidth);
    float targetLeft = clampF(aimCenterX - (float)(config.paddleWidth - 1) * 0.5f, 0.0f, maxLeft);
    float maxStep = config.paddleMoveSpeed * totalMult * dt;
    float diff = targetLeft - p.paddleX;
    if (diff > maxStep) diff = maxStep;
    else if (diff < -maxStep) diff = -maxStep;
    p.moveBy(diff, config);
  }

  // Non-hackable objective score for Agent 3 (Speed-RL):
  // Allows fast 3-ball effective speeds (~70..95 c/s) needed for >90% WR without overspeed penalty!
  float computeSpeedFitness(float avgRatio, float winRate) const {
    float perf = clampF(avgRatio, 0.0f, 1.0f);
    float simTraySpd = config.paddleMoveSpeed * currentTrayGear;
    float idealSimSpd = 24.0f + (float)(activeBalls - 1) * 24.0f;
    float overRatio = fmaxf(0.0f, (simTraySpd - idealSimSpd * 1.25f) / idealSimSpd);
    float overspeedPenalty = fminf(overRatio * 40.0f, 80.0f);
    return (levelSpeed * 55.0f + (float)activeBalls * 25.0f) * perf * (0.45f + 0.55f * winRate)
         + winRate * 160.0f
         - overspeedPenalty;
  }

  // Execute Agent 3 macro action (game speed & base tray move speed, every 3 episodes)
  float executeSpeedAction(int action) {
    float penalty = 0.0f;

    switch (action) {
      case 0: // HOLD
        break;
      case 1: // GAME SPD+ (levelSpeed)
        if (levelSpeed < config.maxSpeedScale - 0.01f) {
          levelSpeed = clampF(levelSpeed * 1.10f, 0.50f, config.maxSpeedScale);
        } else {
          penalty = -1.0f;
        }
        break;
      case 2: // GAME SPD- (levelSpeed)
        if (levelSpeed > 0.55f) {
          levelSpeed = clampF(levelSpeed * 0.90f, 0.50f, config.maxSpeedScale);
        } else {
          penalty = -1.0f;
        }
        break;
      case 3: // TRAY SPD+ (config.paddleMoveSpeed, realistic servo cap 45 c/s)
        if (config.paddleMoveSpeed < 44.5f) {
          config.paddleMoveSpeed = clampF(config.paddleMoveSpeed * 1.10f + 0.4f, 6.0f, 45.0f);
        } else {
          penalty = -1.0f;
        }
        break;
      case 4: // TRAY SPD- (config.paddleMoveSpeed)
        if (config.paddleMoveSpeed > 6.5f) {
          config.paddleMoveSpeed = clampF(config.paddleMoveSpeed * 0.90f, 6.0f, 45.0f);
        } else {
          penalty = -1.0f;
        }
        break;
      default:
        break;
    }

    lastSpeedAction = action;
    aiDecision = SpeedQLearningAgent::actionName(action);
    return penalty;
  }

  // Execute Agent 3 fast 20ms action (precise fine/coarse speed mult control, capped 0.35..2.80x)
  float executeSpeedFastAction(int action) {
    float penalty = 0.0f;
    switch (action) {
      case 0: // MULT HOLD
        break;
      case 1: // MULT -0.20 (coarse brake)
        if (currentTrayGear > 0.36f) currentTrayGear = clampF(currentTrayGear - 0.20f, 0.35f, 2.80f);
        else penalty = -0.5f;
        break;
      case 2: // MULT -0.05 (fine brake)
        if (currentTrayGear > 0.36f) currentTrayGear = clampF(currentTrayGear - 0.05f, 0.35f, 2.80f);
        else penalty = -0.5f;
        break;
      case 3: // MULT +0.05 (fine boost)
        if (currentTrayGear < 2.79f) currentTrayGear = clampF(currentTrayGear + 0.05f, 0.35f, 2.80f);
        else penalty = -0.5f;
        break;
      case 4: // MULT +0.20 (coarse boost)
        if (currentTrayGear < 2.79f) currentTrayGear = clampF(currentTrayGear + 0.20f, 0.35f, 2.80f);
        else penalty = -0.5f;
        break;
      default:
        break;
    }
    lastSpeedFastAction = action;
    return penalty;
  }

  // Agent 3 fast 20ms step reward: accelerate when far, brake smoothly when aligned
  float computeSpeedMultReward(float oldAbsDx, float newAbsDx, float ballY, float vy) const {
    float r = lastSpeedFastPenalty;
    float urgBoost = (vy >= 0.0f && ballY >= 4.0f) ? 1.5f : 1.0f;
    if (newAbsDx < oldAbsDx - 0.03f) {
      r += 0.25f * urgBoost;
    } else if (newAbsDx > oldAbsDx + 0.03f) {
      r -= (currentTrayGear > 1.35f ? 0.40f : 0.25f) * urgBoost;
    }

    if (newAbsDx < 0.75f) {
      // Smooth arrival braking prevents overshoot; stay neutral on gear so multi-ball stays responsive
      r += (activeBalls >= 2) ? ((currentTrayGear >= 1.50f && currentTrayGear <= 2.40f) ? 0.25f : 0.0f)
                              : ((currentTrayGear <= 1.30f) ? 0.20f : 0.0f);
    } else if (newAbsDx >= 2.0f && (vy >= 0.0f || activeBalls >= 2)) {
      // Far from target: reward responsive high gear (critical for 2B/3B catches!)
      r += (currentTrayGear >= 1.80f && currentTrayGear <= 2.65f) ? 0.35f : -0.15f;
    }
    return clampF(r, -2.0f, 2.0f);
  }

  // Run one 20ms Agent 3 fast decision cycle for precise speed mult control
  void updateSpeedMult20ms(const BallPhysics &ub, float paddleCenterX, float targetX = -1.0f) {
    float refX = (targetX >= 0.0f) ? targetX : ub.ballX;
    float curAbsDx = fabsf(refX - paddleCenterX);
    int curState = speedAgent.encodeFastState(curAbsDx, ub.ballY, ub.velocityY, currentTrayGear, levelSpeed);

    if (speedAgent.fastHasPrev) {
      float reward = computeSpeedMultReward(speedAgent.fastPrevAbsDx, curAbsDx, ub.ballY, ub.velocityY);
      speedAgent.learnFast(speedAgent.fastPrevState, speedAgent.fastPrevAction, reward, curState, false);
    }

    int act = speedAgent.chooseFastAction(curState);
    lastSpeedFastPenalty = executeSpeedFastAction(act);

    speedAgent.fastHasPrev    = true;
    speedAgent.fastPrevState  = curState;
    speedAgent.fastPrevAction = act;
    speedAgent.fastPrevAbsDx  = curAbsDx;
  }

  // Balanced multi-ball fitness: targets ~20% 1-ball, ~30% 2-ball, ~50% 3-ball
  // via rolling EMA share (prevents camping exclusively at 1, 2, or 3 balls!)
  float computeMetaFitness(float avgRatio, float winRate) const {
    static const float kTargetShare[GAME_MAX_BALLS] = {0.20f, 0.30f, 0.50f};
    int bIdx = (activeBalls >= 1 && activeBalls <= GAME_MAX_BALLS) ? (activeBalls - 1) : 0;
    float perf = clampF(avgRatio, 0.0f, 1.0f);
    float tightBonus = (float)getTrayTightnessPct() * 0.40f;
    float winFactor = 0.70f + 0.30f * winRate;
    float balanceBonus = clampF((kTargetShare[bIdx] - metaBallShare[bIdx]) * 650.0f, -260.0f, 260.0f);
    return ((float)activeBalls * 145.0f + levelSpeed * 45.0f + tightBonus) * perf * winFactor
         + winRate * 60.0f
         + balanceBonus;
  }

  // Execute a Meta-RL action (ONLY limits enforced: 1..3 balls & balanced tray width!)
  // Speed, speed mult & tray move speed are owned by Agent 3 (SpeedQLearningAgent).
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
          speedAgent.boostExploration(0.18f);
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
          speedAgent.boostExploration(0.15f);
        } else {
          penalty = -1.5f;
        }
        break;
      case 3: // TRAY -1 (within balanced bounds)
        if (config.paddleWidth > minW) {
          setPaddleWidthSafe(config.paddleWidth - 1);
        } else {
          penalty = -1.5f;
        }
        break;
      case 4: // TRAY +1 (within balanced bounds)
        if (config.paddleWidth < maxW) {
          setPaddleWidthSafe(config.paddleWidth + 1);
        } else {
          penalty = -1.5f;
        }
        break;
      case 5: // GRAV UP (stable Earth-like band 7.0..16.0 m/s^2)
        if (config.gravity < 15.8f) {
          setGravitySafe(clampF(config.gravity * 1.06f, 7.0f, 16.0f));
        } else {
          penalty = -1.0f;
        }
        break;
      case 6: // GRAV DN (stable Earth-like band 7.0..16.0 m/s^2)
        if (config.gravity > 7.2f) {
          setGravitySafe(clampF(config.gravity * 0.94f, 7.0f, 16.0f));
        } else {
          penalty = -1.0f;
        }
        break;
      case 7: // VX/ARC+ (bounded real launch velocity & realistic damped walls)
        config.initVelX        = clampF(config.initVelX * 1.04f, 2.8f, 6.5f);
        config.maxVelX         = clampF(config.initVelX * 2.15f, 6.0f, 14.0f);
        config.initVelY        = clampF(config.initVelY - 0.25f, -11.0f, -5.5f);
        config.minBounceVelY   = clampF(config.minBounceVelY + 0.20f, 6.0f, 12.0f);
        config.maxBounceVelY   = clampF(config.maxBounceVelY + 0.20f, config.minBounceVelY + 0.5f, 14.0f);
        config.wallDamping     = clampF(config.wallDamping + 0.002f, 0.92f, 0.995f);
        break;
      case 8: // VX/ARC-
        config.initVelX        = clampF(config.initVelX * 0.96f, 2.8f, 6.5f);
        config.maxVelX         = clampF(config.initVelX * 2.15f, 6.0f, 14.0f);
        config.initVelY        = clampF(config.initVelY + 0.25f, -11.0f, -5.5f);
        config.minBounceVelY   = clampF(config.minBounceVelY - 0.20f, 6.0f, 12.0f);
        config.maxBounceVelY   = clampF(config.maxBounceVelY - 0.20f, config.minBounceVelY + 0.5f, 14.0f);
        config.wallDamping     = clampF(config.wallDamping - 0.002f, 0.92f, 0.995f);
        break;
      case 9: // RL TUNE (gentle NN refinement; safe learning-rate band!)
        if (aiDecisionIntervalMs > 12UL) {
          aiDecisionIntervalMs = (aiDecisionIntervalMs > 16UL) ? (aiDecisionIntervalMs - 4UL) : 12UL;
        }
        rlAgent.alpha = clampF(rlAgent.alpha + ((episodesSinceWin >= 15) ? 0.001f : -0.0005f), 0.002f, 0.015f);
        rlAgent.gamma = clampF(rlAgent.gamma, 0.85f, 0.96f);
        if (episodesSinceWin >= 20) {
          rlAgent.boostExploration(0.08f);
        }
        break;
      default:
        break;
    }

    lastMetaAction = action;
    aiDecision = MetaQLearningAgent::actionName(action);
    return penalty;
  }

  // 100% PURE TRI-AGENT Q-LEARNING EPISODE HOOK (Agent 1 play, Agent 2 arena, Agent 3 speed)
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

    int statBIdx = (activeBalls >= 1 && activeBalls <= GAME_MAX_BALLS) ? (activeBalls - 1) : 0;
    ballEp[statBIdx]++;
    if (won) ballWins[statBIdx]++;

    metaWindowCount++;
    if (won) metaWindowWins++;
    metaWindowRatioSum += ratio;

    speedWindowCount++;
    if (won) speedWindowWins++;
    speedWindowRatioSum += ratio;

    if (won) {
      consecutiveWins++;
      consecutiveLosses = 0;
      episodesSinceWin = 0;
      lastWinSpeed    = levelSpeed;
      lastWinGravity  = config.gravity;
      lastWinInitVelX = config.initVelX;
      lastWinTrayW    = config.paddleWidth;
      if (levelSpeed > maxAchievedSpeed) maxAchievedSpeed = levelSpeed;
      if (activeBalls == GAME_MAX_BALLS && levelSpeed > best3BallSpeed) {
        best3BallSpeed = levelSpeed;
        saveForceNow = true;
      }
    } else {
      consecutiveWins = 0;
      consecutiveLosses++;
      episodesSinceWin++;
    }

    // Every SPEED_WINDOW_EPS episodes, Agent 3 (Speed-RL) learns & adjusts game speed, speed mult & tray speed
    if (speedWindowCount >= SPEED_WINDOW_EPS) {
      float spWinRate  = (float)speedWindowWins / (float)speedWindowCount;
      float spAvgRatio = speedWindowRatioSum / (float)speedWindowCount;
      speedWindowCount    = 0;
      speedWindowWins     = 0;
      speedWindowRatioSum = 0.0f;

      float spFitness = computeSpeedFitness(spAvgRatio, spWinRate);
      int curSpeedState = speedAgent.encodeState(levelSpeed, currentTrayGear, spAvgRatio, spWinRate, config.paddleMoveSpeed);
      if (speedAgent.hasPrev) {
        float spDelta = spFitness - speedAgent.prevFitness;
        float spReward = spDelta * 0.14f + spFitness * 0.015f + lastInvalidSpeedPenalty;
        spReward = clampF(spReward, -30.0f, 30.0f);
        speedAgent.learn(speedAgent.prevState, speedAgent.prevAction, spReward, curSpeedState);
      }

      int spAction = speedAgent.chooseAction(curSpeedState);
      lastInvalidSpeedPenalty = executeSpeedAction(spAction);

      speedAgent.hasPrev     = true;
      speedAgent.prevState   = curSpeedState;
      speedAgent.prevAction  = spAction;
      speedAgent.prevFitness = spFitness;
    }

    // Every META_WINDOW_EPS episodes, Agent 2 (Meta-RL Q-table) learns from reward & chooses next arena action
    if (metaWindowCount >= META_WINDOW_EPS) {
      float winRate  = (float)metaWindowWins / (float)metaWindowCount;
      float avgRatio = metaWindowRatioSum / (float)metaWindowCount;
      metaWindowCount    = 0;
      metaWindowWins     = 0;
      metaWindowRatioSum = 0.0f;

      float curFitness = computeMetaFitness(avgRatio, winRate);
      currentFitness = curFitness;
      if (curFitness > bestFitness) bestFitness = curFitness;

      // Update rolling share across 1 / 2 / 3 balls so Agent 2 rotates smoothly
      int curBIdx = (activeBalls >= 1 && activeBalls <= GAME_MAX_BALLS) ? (activeBalls - 1) : 0;
      for (int i = 0; i < GAME_MAX_BALLS; i++) {
        metaBallShare[i] = metaBallShare[i] * 0.96f + ((i == curBIdx) ? 0.04f : 0.0f);
      }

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
  }

  // LIVE ON-DEVICE TINY NEURAL NETWORK PADDLE CONTROL (Agent 1):
  //   - Sees all 1..3 active balls via exact wall-folded landing X & TTL
  //   - Picks safe catch offset [EDGE L .. EDGE R] to pre-position for Ball 2 & 3
  //   - Trains purely live on-device (no automatic background burst!)
  //   - Speed mult (currentTrayGear) is still owned by Agent 3 (SpeedQLearningAgent)
  void updatePaddleRL(float dt, unsigned long nowMs) {
    float stateVec[NN_IN_DIM];
    int urgentIdx = 0;
    float lx1 = paddle.getCenterX(), lx2 = lx1;
    bool has2 = false;
    TinyNNAgent::encodeState(balls, activeBalls, config, paddle.getCenterX(),
                             stateVec, urgentIdx, lx1, lx2, has2);
    lastUrgentIdx = urgentIdx;
    const BallPhysics &ub = balls[urgentIdx];
    lastReboundBlendPct = 100; // Wall-folded landing predictor active!

    if (lastDecisionMs == 0 || (nowMs - lastDecisionMs >= aiDecisionIntervalMs)) {
      lastDecisionMs = nowMs;

      if (rlAgent.hasPrev) {
        float r = has2 ? ((16.0f - fabsf(paddle.getCenterX() - lx2)) * 0.03f) : 0.0f;
        rlAgent.pushTransition(rlAgent.prevState, rlAgent.prevAction, r, stateVec, false);
      }

      currentRlAction = rlAgent.chooseAction(stateVec, rlAgent.isExamEpisode());
      rlAgent.hasPrev = true;
      memcpy(rlAgent.prevState, stateVec, sizeof(stateVec));
      rlAgent.prevAction = currentRlAction;

      nnDecisionCounter++;
      if ((nnDecisionCounter % 4) == 0) {
        rlAgent.trainMiniBatch(4); // ~50 us on ESP32-C3 (<0.3% CPU!)
      }
    }

    lastAimX = TinyNNAgent::actionToAimX(currentRlAction, lx1, config);

    if (lastSpeedDecisionMs == 0 || (nowMs - lastSpeedDecisionMs >= SPEED_DECISION_INTERVAL_MS)) {
      lastSpeedDecisionMs = nowMs;
      updateSpeedMult20ms(ub, paddle.getCenterX(), lastAimX);
    }

    applyAimToPaddleSmooth(paddle, lastAimX, dt, levelSpeed);
  }

  void beginCountdown(unsigned long nowMs) {
    // 3-2-1 start countdown animation removed — jump straight into gameplay!
    countdownActive = false;
    state = GAME_PLAYING;
    stateEnterMs = nowMs;
    lastUpdateMs = nowMs;
    lastDecisionMs = 0;
    lastSpeedDecisionMs = 0;
    score = 0;
    scoreTracker.onRunStart();
    lastRoundWon = false;
    rlAgent.resetEpisode();
    speedAgent.resetFastEpisode();
    spawnAllActiveBalls();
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

      case GAME_OVER: {
        int finalCatches = scoreTracker.getLastRunCatches();
        scoreAnimator.renderFrame(screenBuf,
                                  GAME_PANEL_START * 8,
                                  finalCatches,
                                  dig6x8,
                                  lastRoundWon,
                                  (finalCatches > 0 && finalCatches >= highScore),
                                  nowMs - stateEnterMs);
        renderer.flushGamePanels();
        break;
      }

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
