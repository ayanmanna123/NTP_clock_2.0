#ifndef GAME_ENGINE_H
#define GAME_ENGINE_H

#include <Arduino.h>
#include "GameState.h"
#include "BallPhysics.h"
#include "PaddleController.h"
#include "GameInput.h"
#include "GameRenderer.h"

// =======================================================================
// GameEngine: Main Non-Blocking Ball Balancing Game Controller
//   - Coordinates GameState, BallPhysics, PaddleController, GameInput,
//     and GameRenderer on Panels 0..1 (16x8)
//   - Never touches clock Panels 2..7 (cols 16..63)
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
  bool isEnabled() const { return state != CLOCK_MODE; }
  bool isAutoPlay() const { return autoPlay; }
  int getScore() const { return score; }
  int getHighScore() const { return highScore; }
  float getSpeedScale() const { return physics.speedScale; }

  void setAutoPlay(bool enable) {
    autoPlay = enable;
    input.reset();
    if (autoPlay) {
      pickNextAiAimOffset();
      // If sitting idle in GAME_READY when AI is turned ON, auto-launch!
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
        // Immediately render first ready frame on Panels 0..1 ONLY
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
    unsigned long nowMs = millis();
    input.triggerStart(nowMs);
  }

  // Non-blocking tick called continuously from loop() when Game Mode is ON.
  // Updates physics & renders ONLY Panels 0..1 at ~60 Hz.
  void tick(byte *screenBuf) {
    if (state == CLOCK_MODE) return;

    unsigned long nowMs = millis();
    input.update(nowMs);

    float dt = (float)(nowMs - lastUpdateMs) / 1000.0f;
    lastUpdateMs = nowMs;
    if (dt < 0.0f) dt = 0.0f;
    if (dt > 0.05f) dt = 0.05f;

    // Handle debounced Start/Restart trigger cleanly across states
    if (input.consumeStartPressed()) {
      if (state == GAME_READY && !countdownActive) {
        beginCountdown(nowMs);
      } else if (state == GAME_OVER || state == GAME_PLAYING || (state == GAME_READY && countdownActive)) {
        state = GAME_RESTART;
        stateEnterMs = nowMs;
        countdownActive = false;
      }
    }

    // Paddle control: smart predictive ESP32 AI when Auto-Play is ON, manual otherwise
    if (state == GAME_PLAYING) {
      if (autoPlay) {
        updatePaddleAI(dt);
      } else {
        updatePaddleFromInput(dt);
      }
    } else if (state == GAME_READY && !autoPlay) {
      updatePaddleFromInput(dt);
    }

    // State machine update
    switch (state) {
      case GAME_READY: {
        physics.hoverAbovePaddle(config, paddle.getCenterX(), nowMs);
        if (countdownActive) {
          unsigned long elapsed = nowMs - stateEnterMs;
          if (elapsed >= config.countdownMs) {
            state = GAME_PLAYING;
            stateEnterMs = nowMs;
            score = 0;
            countdownActive = false;
            physics.reset(config, paddle.getCenterX());
          }
        }
        break;
      }

      case GAME_PLAYING: {
        bool hitPaddle = false;
        bool hitWall = false;
        bool missedBottom = false;

        physics.update(dt, config, paddle.paddleX, score, hitPaddle, hitWall, missedBottom);

        if (hitPaddle) {
          score++;
          lastScore = score;
          lastHitAnimMs = nowMs;
          pickNextAiAimOffset(); // Vary next catch edge for dynamic, realistic arcs
          if (score > highScore) {
            highScore = score;
            highScoreDirty = true;
          }
        }
        if (hitWall) {
          lastWallAnimMs = nowMs;
        }
        if (missedBottom) {
          lastScore = score;
          state = GAME_OVER;
          stateEnterMs = nowMs;
        }
        break;
      }

      case GAME_OVER: {
        // Auto-restart after displaying the score when ESP32 AI mode is active
        if (autoPlay && (nowMs - stateEnterMs >= config.autoRestartMs)) {
          state = GAME_RESTART;
          stateEnterMs = nowMs;
        }
        break;
      }

      case GAME_RESTART: {
        if (nowMs - stateEnterMs >= config.restartAnimMs) {
          paddle.reset(config);
          score = 0;
          state = GAME_READY;
          beginCountdown(nowMs);
        }
        break;
      }

      default:
        break;
    }

    // Render Panels 0..1 at ~60 Hz (16ms frame cadence) without touching clock panels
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
    // Deliberately aim across left/center/right of the 3-LED paddle for lively arcs
    aiAimOffset = ((float)random(-70, 71) / 100.0f);
  }

  void updatePaddleAI(float dt) {
    float predictedX = physics.predictLandingX(config, score);
    float desiredOffset = aiAimOffset;

    // Keep paddle safely inside walls on extreme corner bounces
    if (predictedX < 1.2f && desiredOffset < 0.0f) desiredOffset = 0.0f;
    if (predictedX > (float)(config.arenaWidth - 2) && desiredOffset > 0.0f) desiredOffset = 0.0f;

    float centerTarget = predictedX - desiredOffset;
    aiTargetX = centerTarget - (float)(config.paddleWidth - 1) * 0.5f;

    float maxLeft = (float)(config.arenaWidth - config.paddleWidth);
    if (aiTargetX < 0.0f) aiTargetX = 0.0f;
    if (aiTargetX > maxLeft) aiTargetX = maxLeft;

    // Smooth, efficient anticipation: relaxed while rising, crisp while descending
    float trackScale = (physics.velocityY > 0.0f) ? 1.15f : 0.48f;
    float scaledSpeedScale = physics.speedScale;
    if (scaledSpeedScale < 1.0f) scaledSpeedScale = 1.0f;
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
    if (stepDelta != 0) {
      paddle.moveBy((float)stepDelta, config);
    }

    if (input.hasActiveTarget()) {
      float targetX = input.getTargetNormalized() * (float)(config.arenaWidth - config.paddleWidth);
      paddle.moveToward(targetX, dt, config);
      if (fabsf(targetX - paddle.paddleX) < 0.05f) {
        input.clearTarget();
      }
    } else if (input.isLeftHeld()) {
      paddle.moveLeft(dt, config);
    } else if (input.isRightHeld()) {
      paddle.moveRight(dt, config);
    }
  }

  void renderCurrentState(byte *screenBuf, unsigned long nowMs) {
    switch (state) {
      case GAME_READY:
        renderer.renderReady(screenBuf,
                             countdownActive,
                             nowMs - stateEnterMs,
                             config.countdownMs,
                             physics.getDrawX(config.arenaWidth),
                             physics.getDrawY(config.arenaHeight),
                             paddle.getDrawX(config),
                             paddle.rowY,
                             paddle.width,
                             dig3x8);
        break;

      case GAME_PLAYING: {
        unsigned long hitAge = (lastHitAnimMs > 0) ? (nowMs - lastHitAnimMs) : 9999UL;
        unsigned long wallAge = (lastWallAnimMs > 0) ? (nowMs - lastWallAnimMs) : 9999UL;
        bool milestone = (score > 0 && (score % 5) == 0);
        renderer.renderPlaying(screenBuf,
                               physics.getDrawX(config.arenaWidth),
                               physics.getDrawY(config.arenaHeight),
                               paddle.getDrawX(config),
                               paddle.rowY,
                               paddle.width,
                               hitAge,
                               wallAge,
                               score,
                               milestone);
        break;
      }

      case GAME_OVER:
        renderer.renderGameOver(screenBuf,
                                lastScore,
                                highScore,
                                nowMs - stateEnterMs,
                                dig3x8);
        break;

      case GAME_RESTART:
        renderer.renderRestart(screenBuf,
                               nowMs - stateEnterMs,
                               config.restartAnimMs);
        break;

      default:
        break;
    }
  }
};

#endif // GAME_ENGINE_H
