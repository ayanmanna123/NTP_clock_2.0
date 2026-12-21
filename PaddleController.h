#ifndef PADDLE_CONTROLLER_H
#define PADDLE_CONTROLLER_H

#include <Arduino.h>
#include <math.h>
#include "GameState.h"

// =======================================================================
// PaddleController: Horizontal-Only 3-LED Paddle with Smooth Movement
//   - Always occupies exactly cfg.paddleWidth (3) LEDs on row cfg.paddleY
//   - Strictly clamped inside [0, cfg.arenaWidth - cfg.paddleWidth]
// =======================================================================
class PaddleController {
public:
  float paddleX = 6.0f; // Floating-point left edge (0.0 .. 13.0 for 16x8 arena)
  int   width   = 3;
  int   rowY    = 7;

  PaddleController() {}

  void reset(const GameConfig &cfg) {
    width = cfg.paddleWidth;
    rowY  = cfg.paddleY;
    float maxLeft = (float)(cfg.arenaWidth - width);
    paddleX = maxLeft * 0.5f;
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

  void stepLeft(const GameConfig &cfg) {
    moveBy(-1.0f, cfg);
  }

  void stepRight(const GameConfig &cfg) {
    moveBy(1.0f, cfg);
  }

  // Smoothly chase a target left-edge X coordinate (used by web touch/drag slider)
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

#endif // PADDLE_CONTROLLER_H
