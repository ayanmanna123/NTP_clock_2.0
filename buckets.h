#ifndef BUCKETS_H
#define BUCKETS_H

#include <Arduino.h>
#include <math.h>

// =======================================================================
// Dual 8x8 Water-Bucket Physics Engine
//   - Left  (Panel 0, cols 0..7):  24-Hour Bucket (8 rows x 3 exact hrs/row)
//   - Right (Panel 7, cols 56..63): 60-Min Bucket (8 rows x 8 sub-levels/row)
//
// Brightness model:
//   100% = whatever CMD_INTENSITY the user / auto-brightness has currently set.
//   Broken into 4 lit software-PWM stages (+ OFF):
//     0 = 0%   (OFF)
//     1 = 25%  (Stage 1 - Dim)
//     2 = 50%  (Stage 2 - Low-Med)
//     3 = 75%  (Stage 3 - Med-High)
//     4 = 100% (Stage 4 - Full user brightness)
//
// Vertical orientation matches dig6x8 in fonts.h (ROTATE 90):
//   y = 0 -> bit 0 (0x01) = TOP row
//   y = 7 -> bit 7 (0x80) = BOTTOM row
// =======================================================================

#define BUCKET_LEFT  0
#define BUCKET_RIGHT 1
#define BUCKET_SIZE  8
#define BUCKET_PWM_STAGES 4
#define BUCKET_MAX_SPLASH 4

enum BucketState {
  BUCKET_IDLE = 0,
  BUCKET_FALLING,
  BUCKET_SPLASH,
  BUCKET_RIPPLE,
  BUCKET_FULL_HOLD,
  BUCKET_DRAINING
};

struct SplashDrop {
  bool active;
  float x;
  float y;
  float vx;
  float vy;
  float life;     // 1.0 -> 0.0
  float maxLife;
};

struct WaterBucket {
  bool isMinuteBucket;   // false = 24h (left), true = 60m (right)
  int maxValue;          // 24 or 60
  bool initialized;

  int displayValue;      // Value currently rendered as water height
  int targetValue;       // Value to lock in after drop/ripple settles
  int lastTimeValue;     // Last observed hour24 or minute from clock
  bool pendingDrainAfterDrop;
  bool testModeDrain;    // True when running Web UI test drain

  BucketState state;
  unsigned long stateStartMs;

  // Falling drop physics (in matrix row/col coordinates)
  int dropX;
  int lastDropX;
  float dropY;
  float dropVy;
  float impactY;
  bool impactDipActive;

  // Splash crown droplets
  SplashDrop splash[BUCKET_MAX_SPLASH];

  // 1D damped surface wave across the 8 columns
  float ripplePos[BUCKET_SIZE];
  float rippleVel[BUCKET_SIZE];

  // Drain animation progress (0.0 = full, 1.0 = empty)
  float drainProgress;

  // Rendered 8x8 pixel brightness buffer: buf[y][x] in {0, 1, 2, 3, 4}
  uint8_t buf[BUCKET_SIZE][BUCKET_SIZE];
};

static WaterBucket waterBuckets[2];
static unsigned long lastBucketUpdateMs = 0;

// Balanced PWM phase order so 50% flashes ON-OFF-ON-OFF instead of ON-ON-OFF-OFF
// (doubles perceived refresh frequency and reduces flicker)
static const uint8_t BUCKET_PWM_ORDER[BUCKET_PWM_STAGES] = {0, 2, 1, 3};

inline int bucketClampInt(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

inline void resetBucketSplash(WaterBucket &b) {
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    b.splash[i].active = false;
  }
}

inline void resetBucketRipple(WaterBucket &b) {
  for (int x = 0; x < BUCKET_SIZE; x++) {
    b.ripplePos[x] = 0.0f;
    b.rippleVel[x] = 0.0f;
  }
}

inline void initBucket(WaterBucket &b, bool isMinute) {
  b.isMinuteBucket = isMinute;
  b.maxValue = isMinute ? 60 : 24;
  b.initialized = false;
  b.displayValue = 0;
  b.targetValue = 0;
  b.lastTimeValue = -1;
  b.pendingDrainAfterDrop = false;
  b.testModeDrain = false;
  b.state = BUCKET_IDLE;
  b.stateStartMs = millis();
  b.dropX = 3;
  b.lastDropX = -1;
  b.dropY = -1.0f;
  b.dropVy = 0.0f;
  b.impactY = 7.0f;
  b.impactDipActive = false;
  b.drainProgress = 0.0f;
  resetBucketSplash(b);
  resetBucketRipple(b);
  memset(b.buf, 0, sizeof(b.buf));
}

inline void initBuckets() {
  initBucket(waterBuckets[BUCKET_LEFT], false);
  initBucket(waterBuckets[BUCKET_RIGHT], true);
  lastBucketUpdateMs = millis();
}

// Convert a value (0..24 or 0..60) into full rows + top-row partial fill.
//   Left  (24h): fullRows in [0..8], rem in [0..2] (exact 3 hrs/row)
//   Right (60m): fullRows in [0..8], rem in [0..7] (64 sub-steps across 60 min)
inline void computeBucketFill(const WaterBucket &b, int value, int &fullRows, int &rem) {
  value = bucketClampInt(value, 0, b.maxValue);
  if (!b.isMinuteBucket) {
    fullRows = value / 3;
    rem = value % 3;
  } else {
    int subSteps = (value * 64 + 30) / 60;
    subSteps = bucketClampInt(subSteps, 0, 64);
    fullRows = subSteps / 8;
    rem = subSteps % 8;
  }
}

// Row index (0 = top, 7 = bottom) where the falling drop collides with the water.
inline float getBucketSurfaceRow(const WaterBucket &b, int value) {
  int fullRows = 0, rem = 0;
  computeBucketFill(b, value, fullRows, rem);
  int topRow;
  if (fullRows == 0 && rem == 0) {
    topRow = 7; // Bucket empty -> hit bottom floor
  } else if (fullRows >= 8) {
    topRow = 0; // Bucket full -> hit top surface
  } else {
    topRow = (rem > 0) ? (7 - fullRows) : (8 - fullRows);
  }
  return (float)bucketClampInt(topRow, 0, 7);
}

inline void startBucketDrop(WaterBucket &b, int nextValue, bool drainAfter) {
  b.targetValue = bucketClampInt(nextValue, 0, b.maxValue);
  b.pendingDrainAfterDrop = drainAfter;

  // Pick a random column different from the previous drop
  int col = random(0, BUCKET_SIZE);
  if (col == b.lastDropX) {
    col = (col + random(1, BUCKET_SIZE)) % BUCKET_SIZE;
  }
  b.dropX = col;
  b.lastDropX = col;

  b.dropY = -0.6f;
  b.dropVy = 2.2f; // initial gentle release speed (rows/sec)
  b.impactY = getBucketSurfaceRow(b, b.displayValue);
  b.impactDipActive = false;
  resetBucketSplash(b);
  b.state = BUCKET_FALLING;
  b.stateStartMs = millis();
}

inline void spawnBucketSplash(WaterBucket &b) {
  b.impactDipActive = true;

  // Apply impulse to 1D surface wave at drop column
  resetBucketRipple(b);
  b.ripplePos[b.dropX] = -1.15f;
  b.rippleVel[b.dropX] = -3.2f;
  if (b.dropX > 0) b.rippleVel[b.dropX - 1] = 2.1f;
  if (b.dropX < BUCKET_SIZE - 1) b.rippleVel[b.dropX + 1] = 2.1f;

  // Spawn 3 or 4 crown splash droplets arcing left & right
  int count = random(3, 5); // 3 or 4 droplets
  if (count > BUCKET_MAX_SPLASH) count = BUCKET_MAX_SPLASH;

  for (int i = 0; i < count; i++) {
    SplashDrop &p = b.splash[i];
    p.active = true;
    p.x = (float)b.dropX;
    p.y = b.impactY - 0.35f;

    float dir = (i % 2 == 0) ? -1.0f : 1.0f;
    float spread = (i < 2) ? (1.9f + (float)random(0, 12) * 0.1f)
                           : (2.8f + (float)random(0, 14) * 0.1f);
    p.vx = dir * spread;
    p.vy = -(5.8f + (float)random(0, 32) * 0.1f);
    p.maxLife = 0.42f + (float)random(0, 18) * 0.01f;
    p.life = p.maxLife;
  }

  b.state = BUCKET_SPLASH;
  b.stateStartMs = millis();
}

inline void stepBucketRipple(WaterBucket &b, float dt) {
  float nextPos[BUCKET_SIZE];
  const float tension = 38.0f;
  const float damping = 4.2f;
  const float spread = 24.0f;

  for (int x = 0; x < BUCKET_SIZE; x++) {
    // Hooke restoring force toward flat surface + damping
    float accel = -tension * b.ripplePos[x] - damping * b.rippleVel[x];
    // Neighbor coupling with soft wall reflection
    float left = (x > 0) ? b.ripplePos[x - 1] : b.ripplePos[x];
    float right = (x < BUCKET_SIZE - 1) ? b.ripplePos[x + 1] : b.ripplePos[x];
    accel += spread * ((left - b.ripplePos[x]) + (right - b.ripplePos[x]));

    b.rippleVel[x] += accel * dt;
    nextPos[x] = b.ripplePos[x] + b.rippleVel[x] * dt;
  }
  for (int x = 0; x < BUCKET_SIZE; x++) {
    b.ripplePos[x] = nextPos[x];
  }
}

inline void drawBaseWater(WaterBucket &b, unsigned long nowMs, int val) {
  memset(b.buf, 0, sizeof(b.buf));

  int fullRows = 0, rem = 0;
  computeBucketFill(b, val, fullRows, rem);

  // Completed full rows at 100% (Stage 4 = exact user-set brightness)
  for (int r = 0; r < fullRows && r < BUCKET_SIZE; r++) {
    int y = 7 - r;
    for (int x = 0; x < BUCKET_SIZE; x++) {
      b.buf[y][x] = BUCKET_PWM_STAGES;
    }
  }

  // Partial top row broken cleanly across the 4 brightness stages (1..4)
  if (rem > 0 && fullRows < BUCKET_SIZE) {
    int y = 7 - fullRows;
    if (!b.isMinuteBucket) {
      // 24h bucket: exact 3 hrs/row -> rem=1 -> 25% (Stage 1), rem=2 -> 50% (Stage 2)
      uint8_t stage = (rem == 1) ? 1 : 2;
      for (int x = 0; x < BUCKET_SIZE; x++) {
        b.buf[y][x] = stage;
      }
    } else {
      // 60m bucket: 8 monotonic sub-steps using only the 4 exact PWM stages
      //   rem=1 -> 12.5% (half S1)      rem=5 -> 62.5% (half S2, half S3)
      //   rem=2 -> 25.0% (all  S1)      rem=6 -> 75.0% (all  S3)
      //   rem=3 -> 37.5% (half S1, S2)  rem=7 -> 87.5% (half S3, half S4)
      //   rem=4 -> 50.0% (all  S2)      rem=8 -> 100%  (all  S4, full row)
      uint8_t baseStage = (uint8_t)(rem / 2); // 0..3
      bool halfBoost = ((rem & 1) != 0);
      for (int x = 0; x < BUCKET_SIZE; x++) {
        uint8_t s = baseStage;
        if (halfBoost && (((x + y) & 1) == 0)) {
          s++;
        }
        if (s > BUCKET_PWM_STAGES) s = BUCKET_PWM_STAGES;
        b.buf[y][x] = s;
      }
    }
  }

  // Subtle idle surface shimmer so settled water feels gently alive
  if (b.state == BUCKET_IDLE && (fullRows > 0 || rem > 0)) {
    int topY = (rem > 0) ? (7 - fullRows) : (8 - fullRows);
    topY = bucketClampInt(topY, 0, 7);
    int glintX = (int)((nowMs / 480UL) % (BUCKET_SIZE * 2));
    if (glintX < BUCKET_SIZE) {
      if (b.buf[topY][glintX] > 0 && b.buf[topY][glintX] < BUCKET_PWM_STAGES) {
        b.buf[topY][glintX]++;
      } else if (b.buf[topY][glintX] == BUCKET_PWM_STAGES && ((nowMs / 480UL) % 3 == 0)) {
        b.buf[topY][glintX] = BUCKET_PWM_STAGES - 1;
      }
    }
  }
}

inline void renderBucketFrame(WaterBucket &b, unsigned long nowMs) {
  if (b.state == BUCKET_FULL_HOLD) {
    // Full bucket shimmer celebration before draining (~1s)
    for (int y = 0; y < BUCKET_SIZE; y++) {
      for (int x = 0; x < BUCKET_SIZE; x++) {
        int wave = (int)((nowMs / 90UL + x + y) % 4);
        b.buf[y][x] = (wave == 0) ? 2 : ((wave == 1) ? 3 : 4);
      }
    }
    return;
  }

  if (b.state == BUCKET_DRAINING) {
    memset(b.buf, 0, sizeof(b.buf));
    // Smooth top-to-bottom drain across all 8 rows with fading edge
    float remainingRows = (1.0f - b.drainProgress) * 8.0f;
    int fullKeep = (int)floorf(remainingRows);
    float frac = remainingRows - (float)fullKeep;

    for (int r = 0; r < fullKeep && r < BUCKET_SIZE; r++) {
      int y = 7 - r;
      for (int x = 0; x < BUCKET_SIZE; x++) {
        b.buf[y][x] = BUCKET_PWM_STAGES;
      }
    }
    if (fullKeep >= 0 && fullKeep < BUCKET_SIZE && frac > 0.05f) {
      int y = 7 - fullKeep;
      uint8_t drainStage = (uint8_t)bucketClampInt((int)ceilf(frac * BUCKET_PWM_STAGES), 1, BUCKET_PWM_STAGES);
      for (int x = 0; x < BUCKET_SIZE; x++) {
        // Gentle draining funnel dip toward center columns
        int dist = abs(x - 3);
        int adj = (dist <= 1 && drainStage > 1) ? -1 : 0;
        b.buf[y][x] = (uint8_t)bucketClampInt(drainStage + adj, 1, BUCKET_PWM_STAGES);
      }
    }
    return;
  }

  // Base water level (use target value during ripple so level rises smoothly right on impact)
  int waterVal = (b.state == BUCKET_RIPPLE) ? b.targetValue : b.displayValue;
  drawBaseWater(b, nowMs, waterVal);

  // Overlay 1D surface ripple during SPLASH and RIPPLE
  if (b.state == BUCKET_SPLASH || b.state == BUCKET_RIPPLE) {
    int surfY = (int)roundf(getBucketSurfaceRow(b, waterVal));
    for (int x = 0; x < BUCKET_SIZE; x++) {
      float amp = b.ripplePos[x];
      if (amp > 0.18f) {
        // Crest pushes slightly upward into row above
        int crestY = surfY - 1;
        if (crestY >= 0 && crestY < BUCKET_SIZE) {
          uint8_t crestLvl = (amp > 0.55f) ? 3 : ((amp > 0.35f) ? 2 : 1);
          if (crestLvl > b.buf[crestY][x]) b.buf[crestY][x] = crestLvl;
        }
        if (b.buf[surfY][x] < BUCKET_PWM_STAGES) {
          b.buf[surfY][x] = BUCKET_PWM_STAGES;
        }
      } else if (amp < -0.22f) {
        // Trough briefly dims the surface pixel
        if (b.buf[surfY][x] > 1) {
          b.buf[surfY][x] = (amp < -0.60f) ? 1 : (uint8_t)(b.buf[surfY][x] - 1);
        }
      }
    }
  }

  // Overlay falling water drop + velocity-scaled motion trail
  if (b.state == BUCKET_FALLING) {
    int dy = (int)roundf(b.dropY);
    if (dy >= 0 && dy < BUCKET_SIZE) {
      b.buf[dy][b.dropX] = BUCKET_PWM_STAGES; // 100% bright drop head
    }
    int trail1 = dy - 1;
    if (trail1 >= 0 && trail1 < BUCKET_SIZE && b.buf[trail1][b.dropX] < 2) {
      b.buf[trail1][b.dropX] = (b.dropVy > 6.5f) ? 2 : 1; // 25%..50% trail
    }
    if (b.dropVy > 10.0f) {
      int trail2 = dy - 2;
      if (trail2 >= 0 && trail2 < BUCKET_SIZE && b.buf[trail2][b.dropX] < 1) {
        b.buf[trail2][b.dropX] = 1; // faint upper streak
      }
    }
  }

  // Overlay impact crater dip + flying crown splash droplets
  if (b.state == BUCKET_SPLASH) {
    if (b.impactDipActive && (nowMs - b.stateStartMs) < 95UL) {
      int iy = bucketClampInt((int)roundf(b.impactY), 0, 7);
      if (b.buf[iy][b.dropX] > 1) b.buf[iy][b.dropX] = 1;
    }
    for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
      SplashDrop &p = b.splash[i];
      if (!p.active) continue;
      int px = bucketClampInt((int)roundf(p.x), 0, BUCKET_SIZE - 1);
      int py = (int)roundf(p.y);
      if (py >= 0 && py < BUCKET_SIZE) {
        float ratio = (p.maxLife > 0.0f) ? (p.life / p.maxLife) : 0.0f;
        uint8_t lvl = (ratio > 0.72f) ? 4 : ((ratio > 0.45f) ? 3 : ((ratio > 0.22f) ? 2 : 1));
        if (lvl > b.buf[py][px]) b.buf[py][px] = lvl;
      }
    }
  }
}

inline void stepBucketPhysics(WaterBucket &b, float dt, unsigned long nowMs) {
  switch (b.state) {
    case BUCKET_IDLE:
      break;

    case BUCKET_FALLING: {
      const float gravity = 24.0f; // rows / s^2
      b.dropVy += gravity * dt;
      b.dropY += b.dropVy * dt;
      if (b.dropY >= b.impactY) {
        b.dropY = b.impactY;
        spawnBucketSplash(b);
      }
      break;
    }

    case BUCKET_SPLASH: {
      const float splashGravity = 28.0f;
      bool anyActive = false;
      for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
        SplashDrop &p = b.splash[i];
        if (!p.active) continue;
        p.vy += splashGravity * dt;
        p.x += p.vx * dt;
        p.y += p.vy * dt;
        p.life -= dt;

        // Soft bounce off left & right bucket walls
        if (p.x < 0.0f) {
          p.x = 0.0f;
          p.vx = fabsf(p.vx) * 0.55f;
        } else if (p.x > (float)(BUCKET_SIZE - 1)) {
          p.x = (float)(BUCKET_SIZE - 1);
          p.vx = -fabsf(p.vx) * 0.55f;
        }

        // Re-absorbed when falling back into water or life ends
        if (p.life <= 0.0f || (p.vy > 0.0f && p.y >= b.impactY + 0.1f)) {
          p.active = false;
        } else {
          anyActive = true;
        }
      }

      stepBucketRipple(b, dt);

      if (!anyActive || (nowMs - b.stateStartMs) > 650UL) {
        b.impactDipActive = false;
        b.displayValue = b.targetValue;
        if (b.pendingDrainAfterDrop) {
          b.pendingDrainAfterDrop = false;
          b.state = BUCKET_FULL_HOLD;
          b.stateStartMs = nowMs;
        } else {
          b.state = BUCKET_RIPPLE;
          b.stateStartMs = nowMs;
        }
      }
      break;
    }

    case BUCKET_RIPPLE:
      stepBucketRipple(b, dt);
      if ((nowMs - b.stateStartMs) > 950UL) {
        resetBucketRipple(b);
        b.displayValue = b.targetValue;
        b.state = BUCKET_IDLE;
        b.stateStartMs = nowMs;
      }
      break;

    case BUCKET_FULL_HOLD:
      if ((nowMs - b.stateStartMs) >= 1000UL) {
        b.drainProgress = 0.0f;
        b.state = BUCKET_DRAINING;
        b.stateStartMs = nowMs;
      }
      break;

    case BUCKET_DRAINING:
      b.drainProgress += dt / 1.4f; // ~1.4 second drain
      if (b.drainProgress >= 1.0f) {
        b.drainProgress = 1.0f;
        if (b.testModeDrain) {
          // Restore actual clock level after preview drain
          b.testModeDrain = false;
          b.displayValue = (b.lastTimeValue >= 0) ? b.lastTimeValue : 0;
          b.targetValue = b.displayValue;
        } else {
          b.displayValue = 0;
          b.targetValue = 0;
        }
        resetBucketRipple(b);
        b.state = BUCKET_IDLE;
        b.stateStartMs = nowMs;
      }
      break;
  }
}

inline void syncBucketWithTime(WaterBucket &b, int currentVal) {
  currentVal = bucketClampInt(currentVal, 0, b.maxValue - 1);

  if (!b.initialized) {
    // First boot / wake: initialize silently without a drop storm
    b.initialized = true;
    b.lastTimeValue = currentVal;
    b.displayValue = currentVal;
    b.targetValue = currentVal;
    b.state = BUCKET_IDLE;
    return;
  }

  if (currentVal == b.lastTimeValue) {
    return;
  }

  int prev = b.lastTimeValue;
  b.lastTimeValue = currentVal;

  // Rollover (23 -> 0 or 59 -> 0): drop the final drop to 100%, hold full, then drain!
  if (prev == b.maxValue - 1 && currentVal == 0) {
    b.testModeDrain = false;
    startBucketDrop(b, b.maxValue, true);
    return;
  }

  // Normal +1 step -> physics drop!
  int diff = currentVal - prev;
  if (diff > 0 && diff <= 2 && b.state == BUCKET_IDLE) {
    b.testModeDrain = false;
    startBucketDrop(b, currentVal, false);
    return;
  }

  // Large time jump (e.g., NTP resync) or busy draining: snap target cleanly
  if (b.state == BUCKET_IDLE || abs(diff) > 2) {
    b.displayValue = currentVal;
    b.targetValue = currentVal;
    b.pendingDrainAfterDrop = false;
    b.testModeDrain = false;
    resetBucketSplash(b);
    resetBucketRipple(b);
    b.state = BUCKET_IDLE;
  } else {
    b.targetValue = currentVal;
  }
}

// Call frequently from the clock render loop (handles both buckets independently)
inline void updateBuckets(int hour24, int minute) {
  unsigned long nowMs = millis();
  float dt = (float)(nowMs - lastBucketUpdateMs) / 1000.0f;
  lastBucketUpdateMs = nowMs;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.08f) dt = 0.08f; // clamp after blocking carousel/HTTP delays

  syncBucketWithTime(waterBuckets[BUCKET_LEFT], hour24);
  syncBucketWithTime(waterBuckets[BUCKET_RIGHT], minute);

  stepBucketPhysics(waterBuckets[BUCKET_LEFT], dt, nowMs);
  stepBucketPhysics(waterBuckets[BUCKET_RIGHT], dt, nowMs);

  renderBucketFrame(waterBuckets[BUCKET_LEFT], nowMs);
  renderBucketFrame(waterBuckets[BUCKET_RIGHT], nowMs);
}

// Write one 4-stage PWM phase (0..3) into scr[0..7] and scr[56..63]
inline void applyBucketsToScreen(int pwmPhase, byte *screenBuf, int numMax) {
  uint8_t thresh = BUCKET_PWM_ORDER[pwmPhase & 3];

  // Left bucket -> Panel 0 (cols 0..7)
  const WaterBucket &bl = waterBuckets[BUCKET_LEFT];
  for (int x = 0; x < BUCKET_SIZE; x++) {
    byte colByte = 0;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      if (bl.buf[y][x] > thresh) {
        colByte |= (byte)(1 << y);
      }
    }
    screenBuf[x] = colByte;
  }

  // Right bucket -> Panel 7 (cols 56..63)
  int rightOffset = (numMax - 1) * 8;
  const WaterBucket &br = waterBuckets[BUCKET_RIGHT];
  for (int x = 0; x < BUCKET_SIZE; x++) {
    byte colByte = 0;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      if (br.buf[y][x] > thresh) {
        colByte |= (byte)(1 << y);
      }
    }
    screenBuf[rightOffset + x] = colByte;
  }
}

// Trigger a live test drop without altering the displayed clock time
inline void triggerBucketTestDrop(int side) {
  if (side == BUCKET_LEFT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_LEFT];
    if (b.state == BUCKET_IDLE || b.state == BUCKET_RIPPLE) {
      b.testModeDrain = false;
      startBucketDrop(b, b.displayValue, false);
    }
  }
  if (side == BUCKET_RIGHT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_RIGHT];
    if (b.state == BUCKET_IDLE || b.state == BUCKET_RIPPLE) {
      b.testModeDrain = false;
      startBucketDrop(b, b.displayValue, false);
    }
  }
}

// Trigger a full-bucket shimmer + drain animation, then restore current time
inline void triggerBucketTestDrain(int side) {
  unsigned long nowMs = millis();
  if (side == BUCKET_LEFT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_LEFT];
    b.testModeDrain = true;
    b.pendingDrainAfterDrop = false;
    resetBucketSplash(b);
    resetBucketRipple(b);
    b.state = BUCKET_FULL_HOLD;
    b.stateStartMs = nowMs;
  }
  if (side == BUCKET_RIGHT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_RIGHT];
    b.testModeDrain = true;
    b.pendingDrainAfterDrop = false;
    resetBucketSplash(b);
    resetBucketRipple(b);
    b.state = BUCKET_FULL_HOLD;
    b.stateStartMs = nowMs;
  }
}

#endif // BUCKETS_H
