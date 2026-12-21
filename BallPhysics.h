#ifndef BALL_PHYSICS_H
#define BALL_PHYSICS_H

#include <Arduino.h>
#include <math.h>
#include "GameState.h"

// =======================================================================
// BallPhysics: Sub-stepped Floating-Point 2D Physics Engine
//   - Delta-time integration with frame dt clamping
//   - Anti-tunneling sub-steps + swept paddle plane intersection
//   - Position-based paddle bounce angle (left / center / right)
//   - Velocity-scaled gravity ramp so arc height stays readable in 8 rows
//   - Anti-stuck & anti-infinite-loop safeguards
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

    // Start ball calmly centered above the paddle
    ballX = constrainFloat(paddleCenterX, 1.0f, (float)(cfg.arenaWidth - 2));
    ballY = (float)cfg.paddleY - 1.5f;

    float dir = (random(0, 2) == 0) ? -1.0f : 1.0f;
    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;
    velocityX = dir * cfg.initVelX + jitter;
    velocityY = cfg.initVelY;
  }

  // Park ball gently above the paddle while waiting in GAME_READY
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

  // Advance physics by deltaTime seconds using sub-steps to prevent tunneling.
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
    if (deltaTime > 0.05f) deltaTime = 0.05f; // Guard against Wi-Fi/HTTP stalls

    // Difficulty scales speed linearly and gravity quadratically so apex stays
    // cleanly inside the 8-row matrix while hang-time gets progressively shorter.
    speedScale = 1.0f + (float)score * cfg.speedScalePerHit;
    if (speedScale > cfg.maxSpeedScale) speedScale = cfg.maxSpeedScale;
    const float effectiveGravity = gravity * speedScale * speedScale;

    if (paddleCooldown > 0.0f) {
      paddleCooldown -= deltaTime;
      if (paddleCooldown < 0.0f) paddleCooldown = 0.0f;
    }

    // Choose sub-steps so max displacement per step <= 0.25 pixel (no tunneling)
    float speedEst = fmaxf(fabsf(velocityX), fabsf(velocityY) + effectiveGravity * deltaTime);
    int steps = (int)ceilf((speedEst * deltaTime) / 0.25f);
    if (steps < 1) steps = 1;
    if (steps > 12) steps = 12;
    const float stepDt = deltaTime / (float)steps;

    const float minX = 0.0f;
    const float maxX = (float)(cfg.arenaWidth - 1);
    const float minY = 0.0f;
    const float paddlePlaneY = (float)cfg.paddleY - 0.5f; // Top surface of paddle row (y=6.5)

    for (int i = 0; i < steps; i++) {
      const float prevX = ballX;
      const float prevY = ballY;

      velocityY += effectiveGravity * stepDt;
      ballX += velocityX * stepDt;
      ballY += velocityY * stepDt;

      // Left / Right wall bounce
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

      // Top wall bounce
      if (ballY < minY) {
        ballY = minY;
        velocityY = fabsf(velocityY) * cfg.wallDamping;
        if (velocityY < 1.5f) velocityY = 1.5f;
        hitWall = true;
      }

      // Swept paddle collision check (only while moving downward, outside cooldown)
      if (paddleCooldown <= 0.0f && velocityY > 0.0f &&
          prevY <= paddlePlaneY && ballY >= paddlePlaneY) {
        float denom = ballY - prevY;
        float t = (denom > 0.0001f) ? ((paddlePlaneY - prevY) / denom) : 1.0f;
        t = constrainFloat(t, 0.0f, 1.0f);
        float hitX = prevX + (ballX - prevX) * t;

        // Generous fair catch window covering the 3 LEDs + ball radius
        float catchLeft  = paddleX - (cfg.ballRadius + 0.15f);
        float catchRight = paddleX + (float)(cfg.paddleWidth - 1) + (cfg.ballRadius + 0.15f);

        if (hitX >= catchLeft && hitX <= catchRight) {
          ballX = constrainFloat(hitX, minX, maxX);
          ballY = paddlePlaneY - 0.02f; // Strictly above plane to prevent double-hit
          applyPaddleBounce(cfg, paddleX, hitX);
          paddleCooldown = 0.08f;
          hitPaddle = true;
          break; // Finish this frame cleanly after a catch
        }
      }

      // Bottom boundary miss check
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

  // Predict exact X coordinate where the ball will cross the paddle plane (y = 6.5),
  // accounting for gravity, wall damping, and left/right/top wall reflections.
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
    float offset = (hitX - paddleCenter) / halfSpan; // -1.0 (left) .. 0 (center) .. +1.0 (right)
    offset = constrainFloat(offset, -1.0f, 1.0f);

    float jitter = ((float)random(-100, 101) / 100.0f) * cfg.randomVariation;

    // Position-based horizontal deflection + slight preserved spin
    float targetVx = offset * (cfg.maxVelX * 0.78f * speedScale) + velocityX * 0.22f + jitter;
    float maxScaledVx = cfg.maxVelX * speedScale;
    targetVx = constrainFloat(targetVx, -maxScaledVx, maxScaledVx);

    // Prevent getting stuck in an endlessly vertical center bounce loop
    if (fabsf(targetVx) < 0.85f) {
      verticalBounceCount++;
      if (verticalBounceCount >= 2) {
        targetVx = ((random(0, 2) == 0) ? -1.0f : 1.0f) * (1.8f + fabsf(jitter));
        verticalBounceCount = 0;
      }
    } else {
      verticalBounceCount = 0;
    }

    // Center hits go slightly higher; edge hits launch sharper horizontally
    float edgeFactor = fabsf(offset);
    float baseVy = cfg.maxBounceVelY - edgeFactor * (cfg.maxBounceVelY - cfg.minBounceVelY);
    float scaledVy = baseVy * speedScale;

    velocityX = targetVx;
    velocityY = -scaledVy;
  }
};

#endif // BALL_PHYSICS_H
