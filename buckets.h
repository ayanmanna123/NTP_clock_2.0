#ifndef BUCKETS_H
#define BUCKETS_H

#include <Arduino.h>
#include <math.h>

// =======================================================================
// Dual Full 8x8 Water-Bucket Physics Engine
//
// Exact 64-column layout (full 6-panel clock preserved, full 8x8 buckets):
//   Panel 0 Left  (cols 0..7):   Full 8x8 24-Hour Water Bucket
//   Panels 1..6   (cols 8..55):  HH:MM:SS (dig6x8, untouched!)
//   Panel 7 Right (cols 56..63): Full 8x8 60-Min Water Bucket
//
// Brightness model:
//   Bucket hardware CMD_INTENSITY is stepped slightly softer than the clock
//   (3/4 of active intensity when > 0; at hardware min 0, software PWM caps
//   peak bucket stage to 3/4 = 75% so buckets stay softer than clock digits).
//   4 software-PWM stages (+ OFF):
//     0 = 0%   (OFF)
//     1 = 25%  (Stage 1 - Dim)
//     2 = 50%  (Stage 2 - Low-Med / Deep Water)
//     3 = 75%  (Stage 3 - Med-High / Mid Water)
//     4 = 100% (Stage 4 - Peak / Drop & Meniscus)
//
// Visual & Physics features:
//   - Full 8x8 edge-to-edge water on Panel 0 and Panel 7 (no wall/gap)
//   - Hanging faucet drip buildup (25%->50%->75%->100%) before drop falls
//   - Gravity-accelerated drop + velocity-scaled motion trail
//   - Impact crater + 3-4 wall-bouncing crown splash droplets
//   - 1D damped surface ripple reflecting off panel edges (x = 0, x = 7)
//   - Rising air bubbles with gentle horizontal wobble
//   - Depth gradient shading (calmer deep water, bright surface meniscus)
//   - Seconds-tick anticipation shimmer (:55..:59) on right minute bucket
//   - Overflow brimming shimmer + cascading diagonal swirl drain at :00 / 00:00
// =======================================================================

#define BUCKET_LEFT        0
#define BUCKET_RIGHT       1
#define BUCKET_SIZE        8
#define BUCKET_WATER_COLS  8   // Full 8x8 bucket (no wall or gap columns)
#define BUCKET_PWM_STAGES  4
#define BUCKET_MAX_SPLASH  4
#define BUCKET_MAX_BUBBLES 3

enum BucketState {
  BUCKET_IDLE = 0,
  BUCKET_DRIP_BUILD,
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
  float life;     // seconds remaining
  float maxLife;
};

struct WaterBubble {
  bool active;
  float x;
  float y;
  float vy;         // negative (rising upward)
  float wobblePhase;
  float life;
};

struct WaterBucket {
  bool isMinuteBucket;   // false = 24h (left), true = 60m (right)
  int maxValue;          // 24 or 60
  bool initialized;

  int displayValue;      // Value currently rendered as water height
  int targetValue;       // Value to lock in after drop/ripple settles
  int lastTimeValue;     // Last observed hour24 or minute from clock
  int currentSecond;     // Used for :55..:59 anticipation on right bucket
  bool pendingDrainAfterDrop;
  bool testModeDrain;    // True when running Web UI test drain

  BucketState state;
  unsigned long stateStartMs;

  // Hanging drip / falling drop physics (in matrix row/col coordinates)
  int dropX;
  int lastDropX;
  float dropY;
  float dropVy;
  float impactY;
  bool impactDipActive;

  // Crown splash droplets & rising air bubbles
  SplashDrop splash[BUCKET_MAX_SPLASH];
  WaterBubble bubbles[BUCKET_MAX_BUBBLES];
  unsigned long nextAmbientBubbleMs;

  // 1D damped surface wave across all 8 columns
  float ripplePos[BUCKET_WATER_COLS];
  float rippleVel[BUCKET_WATER_COLS];

  // Drain animation progress (0.0 = full, 1.0 = empty)
  float drainProgress;

  // Rendered pixel brightness buffer (values 0..4)
  uint8_t buf[BUCKET_SIZE][BUCKET_WATER_COLS];
};

static WaterBucket waterBuckets[2];
static unsigned long lastBucketUpdateMs = 0;
static bool bucketNightDimCap = false; // Caps Stage 4 -> Stage 3 when HW intensity is already 0

inline void setBucketNightDimCap(bool enable) {
  bucketNightDimCap = enable;
}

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

inline void resetBucketBubbles(WaterBucket &b) {
  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    b.bubbles[i].active = false;
  }
}

inline void resetBucketRipple(WaterBucket &b) {
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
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
  b.currentSecond = 0;
  b.pendingDrainAfterDrop = false;
  b.testModeDrain = false;
  b.state = BUCKET_IDLE;
  b.stateStartMs = millis();
  b.dropX = BUCKET_WATER_COLS / 2;
  b.lastDropX = -1;
  b.dropY = -1.0f;
  b.dropVy = 0.0f;
  b.impactY = 7.0f;
  b.impactDipActive = false;
  b.drainProgress = 0.0f;
  b.nextAmbientBubbleMs = millis() + (unsigned long)random(3500, 7000);
  resetBucketSplash(b);
  resetBucketBubbles(b);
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

inline void spawnBucketBubble(WaterBucket &b, int preferredX, float startY) {
  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    if (!b.bubbles[i].active) {
      WaterBubble &ub = b.bubbles[i];
      ub.active = true;
      int bx = preferredX + random(-1, 2);
      ub.x = (float)bucketClampInt(bx, 0, BUCKET_WATER_COLS - 1);
      ub.y = startY;
      ub.vy = -(1.2f + (float)random(0, 12) * 0.1f); // gentle rise (rows/sec)
      ub.wobblePhase = (float)random(0, 628) * 0.01f;
      ub.life = 1.6f + (float)random(0, 10) * 0.1f;
      return;
    }
  }
}

inline void startBucketDrop(WaterBucket &b, int nextValue, bool drainAfter) {
  b.targetValue = bucketClampInt(nextValue, 0, b.maxValue);
  b.pendingDrainAfterDrop = drainAfter;

  // Pick a random water column different from the previous drop
  int col = random(0, BUCKET_WATER_COLS);
  if (col == b.lastDropX) {
    col = (col + random(1, BUCKET_WATER_COLS)) % BUCKET_WATER_COLS;
  }
  b.dropX = col;
  b.lastDropX = col;

  b.dropY = 0.0f;
  b.dropVy = 1.6f; // initial gentle release speed after drip snaps free
  b.impactY = getBucketSurfaceRow(b, b.displayValue);
  b.impactDipActive = false;
  resetBucketSplash(b);

  // Start with hanging faucet drip anticipation buildup at top row (y = 0)
  // (If water is already right at row 0, skip build and splash directly after quick swell)
  b.state = BUCKET_DRIP_BUILD;
  b.stateStartMs = millis();
}

inline void spawnBucketSplash(WaterBucket &b) {
  b.impactDipActive = true;

  // Apply impulse to 1D surface wave at drop column
  resetBucketRipple(b);
  b.ripplePos[b.dropX] = -1.2f;
  b.rippleVel[b.dropX] = -3.4f;
  if (b.dropX > 0) b.rippleVel[b.dropX - 1] = 2.2f;
  if (b.dropX < BUCKET_WATER_COLS - 1) b.rippleVel[b.dropX + 1] = 2.2f;

  // Spawn 3 or 4 crown splash droplets arcing left & right
  int count = random(3, 5);
  if (count > BUCKET_MAX_SPLASH) count = BUCKET_MAX_SPLASH;

  for (int i = 0; i < count; i++) {
    SplashDrop &p = b.splash[i];
    p.active = true;
    p.x = (float)b.dropX;
    p.y = b.impactY - 0.35f;

    float dir = (i % 2 == 0) ? -1.0f : 1.0f;
    float spread = (i < 2) ? (2.1f + (float)random(0, 14) * 0.1f)
                           : (3.1f + (float)random(0, 15) * 0.1f);
    p.vx = dir * spread;
    p.vy = -(5.9f + (float)random(0, 32) * 0.1f);
    p.maxLife = 0.44f + (float)random(0, 18) * 0.01f;
    p.life = p.maxLife;
  }

  // Push 1-2 trapped air bubbles under the surface if bucket has depth
  int fullRows = 0, rem = 0;
  computeBucketFill(b, b.displayValue, fullRows, rem);
  int depthRows = fullRows + (rem > 0 ? 1 : 0);
  if (depthRows >= 2) {
    spawnBucketBubble(b, b.dropX, 7.0f - (float)random(0, depthRows - 1) * 0.4f);
    if (depthRows >= 4) {
      spawnBucketBubble(b, b.dropX, 7.0f);
    }
  }

  b.state = BUCKET_SPLASH;
  b.stateStartMs = millis();
}

inline void stepBucketRipple(WaterBucket &b, float dt) {
  float nextPos[BUCKET_WATER_COLS];
  const float tension = 36.0f;
  const float damping = 3.9f;
  const float spread = 25.0f;

  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    float accel = -tension * b.ripplePos[x] - damping * b.rippleVel[x];
    float left = (x > 0) ? b.ripplePos[x - 1] : b.ripplePos[x];
    float right = (x < BUCKET_WATER_COLS - 1) ? b.ripplePos[x + 1] : b.ripplePos[x];
    accel += spread * ((left - b.ripplePos[x]) + (right - b.ripplePos[x]));

    b.rippleVel[x] += accel * dt;
    nextPos[x] = b.ripplePos[x] + b.rippleVel[x] * dt;
  }
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.ripplePos[x] = nextPos[x];
  }
}

inline void stepBucketBubbles(WaterBucket &b, float dt, unsigned long nowMs) {
  int fullRows = 0, rem = 0;
  computeBucketFill(b, b.displayValue, fullRows, rem);
  int depthRows = fullRows + (rem > 0 ? 1 : 0);
  float surfaceY = getBucketSurfaceRow(b, b.displayValue);

  // Occasional calm ambient bubble rising in deep water
  if (b.state == BUCKET_IDLE && depthRows >= 3 && (long)(nowMs - b.nextAmbientBubbleMs) >= 0) {
    spawnBucketBubble(b, random(0, BUCKET_WATER_COLS), 7.0f);
    b.nextAmbientBubbleMs = nowMs + (unsigned long)random(4200, 8500);
  }

  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    WaterBubble &ub = b.bubbles[i];
    if (!ub.active) continue;
    ub.y += ub.vy * dt;
    ub.wobblePhase += dt * 7.5f;
    ub.life -= dt;
    if (ub.life <= 0.0f || ub.y <= surfaceY - 0.1f || depthRows < 2) {
      // Pop at the surface with a tiny subtle glint
      int popX = bucketClampInt((int)roundf(ub.x), 0, BUCKET_WATER_COLS - 1);
      if (b.state == BUCKET_IDLE && depthRows >= 2) {
        b.rippleVel[popX] += 0.9f;
      }
      ub.active = false;
    }
  }
}

// Compute 3D depth-gradient water brightness for a completed row:
//   Top meniscus row -> Stage 4 (100% bright catch-light)
//   Upper-mid rows   -> Stage 3 (75%)
//   Deep bottom rows -> Stage 2 (50%)
inline uint8_t getDepthShadedStage(int depthFromSurface) {
  if (depthFromSurface <= 0) return 4; // glowing top surface meniscus
  if (depthFromSurface <= 2) return 3; // mid water (75%)
  return 2;                            // deep calm water (50%)
}

inline void drawBaseWater(WaterBucket &b, unsigned long nowMs, int val) {
  memset(b.buf, 0, sizeof(b.buf));

  int fullRows = 0, rem = 0;
  computeBucketFill(b, val, fullRows, rem);

  int topFullRow = 7 - (fullRows - 1);
  // Completed full rows with subtle 3D depth gradient
  for (int r = 0; r < fullRows && r < BUCKET_SIZE; r++) {
    int y = 7 - r;
    // Distance below the actual water surface (counts partial row above too)
    int depthFromSurf = (y - topFullRow) + (rem > 0 ? 1 : 0);
    uint8_t rowStage = getDepthShadedStage(depthFromSurf);
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      b.buf[y][x] = rowStage;
    }
  }

  // Partial top row broken cleanly across the 4 brightness stages (1..4)
  if (rem > 0 && fullRows < BUCKET_SIZE) {
    int y = 7 - fullRows;
    if (!b.isMinuteBucket) {
      // 24h bucket: exact 3 hrs/row -> rem=1 -> 25% (Stage 1), rem=2 -> 50% (Stage 2)
      uint8_t stage = (rem == 1) ? 1 : 2;
      for (int x = 0; x < BUCKET_WATER_COLS; x++) {
        b.buf[y][x] = stage;
      }
    } else {
      // 60m bucket: 8 monotonic sub-steps using only the 4 exact PWM stages
      uint8_t baseStage = (uint8_t)(rem / 2); // 0..3
      bool halfBoost = ((rem & 1) != 0);
      for (int x = 0; x < BUCKET_WATER_COLS; x++) {
        uint8_t s = baseStage;
        if (halfBoost && (((x + y) & 1) == 0)) {
          s++;
        }
        if (s > BUCKET_PWM_STAGES) s = BUCKET_PWM_STAGES;
        b.buf[y][x] = s;
      }
    }
  }

  // Subtle idle surface shimmer + :55..:59 anticipation wobble on right minute bucket
  if ((fullRows > 0 || rem > 0) && b.state == BUCKET_IDLE) {
    int topY = (rem > 0) ? (7 - fullRows) : (8 - fullRows);
    topY = bucketClampInt(topY, 0, 7);

    bool anticipate = (b.isMinuteBucket && b.currentSecond >= 55);
    unsigned long speedDiv = anticipate ? 150UL : 520UL;
    int glintX = (int)((nowMs / speedDiv) % (BUCKET_WATER_COLS * (anticipate ? 1 : 2)));
    if (glintX < BUCKET_WATER_COLS) {
      if (b.buf[topY][glintX] > 0 && b.buf[topY][glintX] < BUCKET_PWM_STAGES) {
        b.buf[topY][glintX]++;
      } else if (b.buf[topY][glintX] == BUCKET_PWM_STAGES) {
        b.buf[topY][glintX] = anticipate ? 2 : 3;
      }
    }
  }
}

inline void renderBucketFrame(WaterBucket &b, unsigned long nowMs) {
  if (b.state == BUCKET_FULL_HOLD) {
    // Overflow brimming shimmer celebration before draining (~1.2s)
    for (int y = 0; y < BUCKET_SIZE; y++) {
      for (int x = 0; x < BUCKET_WATER_COLS; x++) {
        if (y == 0) {
          // Brimming top row pulses rapidly as if about to spill over
          b.buf[y][x] = (((nowMs / 85UL + x) & 1) == 0) ? 4 : 2;
        } else {
          int wave = (int)((nowMs / 95UL + x + y) % 4);
          b.buf[y][x] = (wave == 0) ? 2 : ((wave == 1) ? 3 : 4);
        }
      }
    }
    return;
  }

  if (b.state == BUCKET_DRAINING) {
    memset(b.buf, 0, sizeof(b.buf));
    // Cascading diagonal swirl drain converging toward bottom center
    const int center = BUCKET_WATER_COLS / 2;
    float p = b.drainProgress;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      for (int x = 0; x < BUCKET_WATER_COLS; x++) {
        float swirlOffset = (float)abs(x - center) * 0.06f + sinf((float)y * 0.9f + p * 12.0f) * 0.03f;
        float rowThreshold = ((float)(y + 1) / (float)BUCKET_SIZE) * 0.85f + swirlOffset;
        float remain = rowThreshold - p;
        if (remain > 0.22f) {
          b.buf[y][x] = getDepthShadedStage(y - (int)(p * 6.0f));
        } else if (remain > 0.14f) {
          b.buf[y][x] = 3;
        } else if (remain > 0.07f) {
          b.buf[y][x] = 2;
        } else if (remain > 0.0f) {
          b.buf[y][x] = 1;
        }
      }
    }
    return;
  }

  // Base water level (use target value during ripple so level rises smoothly right on impact)
  int waterVal = (b.state == BUCKET_RIPPLE) ? b.targetValue : b.displayValue;
  drawBaseWater(b, nowMs, waterVal);

  // Overlay rising air bubbles inside water body (contrasting dimmer/brighter pocket)
  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    const WaterBubble &ub = b.bubbles[i];
    if (!ub.active) continue;
    int bx = bucketClampInt((int)roundf(ub.x + sinf(ub.wobblePhase) * 0.45f), 0, BUCKET_WATER_COLS - 1);
    int by = bucketClampInt((int)roundf(ub.y), 0, BUCKET_SIZE - 1);
    if (b.buf[by][bx] >= 3) {
      b.buf[by][bx] = 1; // visible dark-ish air pocket inside bright water
    } else if (b.buf[by][bx] > 0) {
      b.buf[by][bx] = BUCKET_PWM_STAGES; // bright bubble glint inside dim water
    }
  }

  // Overlay 1D surface ripple during SPLASH and RIPPLE
  if (b.state == BUCKET_SPLASH || b.state == BUCKET_RIPPLE) {
    int surfY = (int)roundf(getBucketSurfaceRow(b, waterVal));
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      float amp = b.ripplePos[x];
      if (amp > 0.16f) {
        int crestY = surfY - 1;
        if (crestY >= 0 && crestY < BUCKET_SIZE) {
          uint8_t crestLvl = (amp > 0.55f) ? 3 : ((amp > 0.34f) ? 2 : 1);
          if (crestLvl > b.buf[crestY][x]) b.buf[crestY][x] = crestLvl;
        }
        if (b.buf[surfY][x] < BUCKET_PWM_STAGES) {
          b.buf[surfY][x] = BUCKET_PWM_STAGES;
        }
      } else if (amp < -0.20f) {
        if (b.buf[surfY][x] > 1) {
          b.buf[surfY][x] = (amp < -0.58f) ? 1 : (uint8_t)(b.buf[surfY][x] - 1);
        }
      }
    }
  }

  // Overlay hanging faucet drip anticipation buildup at y = 0
  if (b.state == BUCKET_DRIP_BUILD) {
    unsigned long elapsed = nowMs - b.stateStartMs;
    // Swells smoothly: 25% -> 50% -> 75% -> 100% over 600ms
    uint8_t dripStage = (elapsed < 150UL) ? 1 : ((elapsed < 300UL) ? 2 : ((elapsed < 450UL) ? 3 : 4));
    b.buf[0][b.dropX] = dripStage;
  }

  // Overlay falling water drop + velocity-scaled motion trail
  if (b.state == BUCKET_FALLING) {
    int dy = (int)roundf(b.dropY);
    if (dy >= 0 && dy < BUCKET_SIZE) {
      b.buf[dy][b.dropX] = BUCKET_PWM_STAGES; // 100% bright drop head
    }
    int trail1 = dy - 1;
    if (trail1 >= 0 && trail1 < BUCKET_SIZE && b.buf[trail1][b.dropX] < 2) {
      b.buf[trail1][b.dropX] = (b.dropVy > 6.5f) ? 2 : 1;
    }
    if (b.dropVy > 10.0f) {
      int trail2 = dy - 2;
      if (trail2 >= 0 && trail2 < BUCKET_SIZE && b.buf[trail2][b.dropX] < 1) {
        b.buf[trail2][b.dropX] = 1;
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
      int px = bucketClampInt((int)roundf(p.x), 0, BUCKET_WATER_COLS - 1);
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
  stepBucketBubbles(b, dt, nowMs);

  switch (b.state) {
    case BUCKET_IDLE:
      break;

    case BUCKET_DRIP_BUILD:
      if ((nowMs - b.stateStartMs) >= 600UL) {
        if (b.impactY <= 0.1f) {
          // Bucket already reaches top row -> splash right away!
          spawnBucketSplash(b);
        } else {
          b.dropY = 0.0f;
          b.dropVy = 1.6f;
          b.state = BUCKET_FALLING;
          b.stateStartMs = nowMs;
        }
      }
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

        // Soft bounce off left & right panel edges
        if (p.x < 0.0f) {
          p.x = 0.0f;
          p.vx = fabsf(p.vx) * 0.55f;
        } else if (p.x > (float)(BUCKET_WATER_COLS - 1)) {
          p.x = (float)(BUCKET_WATER_COLS - 1);
          p.vx = -fabsf(p.vx) * 0.55f;
        }

        if (p.life <= 0.0f || (p.vy > 0.0f && p.y >= b.impactY + 0.1f)) {
          p.active = false;
        } else {
          anyActive = true;
        }
      }

      stepBucketRipple(b, dt);

      if (!anyActive || (nowMs - b.stateStartMs) > 680UL) {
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
      if ((nowMs - b.stateStartMs) > 1050UL) {
        resetBucketRipple(b);
        b.displayValue = b.targetValue;
        b.state = BUCKET_IDLE;
        b.stateStartMs = nowMs;
      }
      break;

    case BUCKET_FULL_HOLD:
      if ((nowMs - b.stateStartMs) >= 1200UL) {
        b.drainProgress = 0.0f;
        b.state = BUCKET_DRAINING;
        b.stateStartMs = nowMs;
      }
      break;

    case BUCKET_DRAINING:
      b.drainProgress += dt / 1.6f; // ~1.6 second diagonal swirl drain
      if (b.drainProgress >= 1.0f) {
        b.drainProgress = 1.0f;
        if (b.testModeDrain) {
          b.testModeDrain = false;
          b.displayValue = (b.lastTimeValue >= 0) ? b.lastTimeValue : 0;
          b.targetValue = b.displayValue;
        } else {
          b.displayValue = 0;
          b.targetValue = 0;
        }
        resetBucketRipple(b);
        resetBucketBubbles(b);
        b.state = BUCKET_IDLE;
        b.stateStartMs = nowMs;
      }
      break;
  }
}

inline void syncBucketWithTime(WaterBucket &b, int currentVal, int currentSec) {
  currentVal = bucketClampInt(currentVal, 0, b.maxValue - 1);
  b.currentSecond = currentSec;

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

  // Rollover (23 -> 0 or 59 -> 0): final drip fills 100%, brims, then swirl-drains!
  if (prev == b.maxValue - 1 && currentVal == 0) {
    b.testModeDrain = false;
    startBucketDrop(b, b.maxValue, true);
    return;
  }

  // Normal +1 step -> faucet drip + physics drop!
  int diff = currentVal - prev;
  if (diff > 0 && diff <= 2 && b.state == BUCKET_IDLE) {
    b.testModeDrain = false;
    startBucketDrop(b, currentVal, false);
    return;
  }

  // Large jump (NTP resync) or busy draining: snap cleanly
  if (b.state == BUCKET_IDLE || abs(diff) > 2) {
    b.displayValue = currentVal;
    b.targetValue = currentVal;
    b.pendingDrainAfterDrop = false;
    b.testModeDrain = false;
    resetBucketSplash(b);
    resetBucketBubbles(b);
    resetBucketRipple(b);
    b.state = BUCKET_IDLE;
  } else {
    b.targetValue = currentVal;
  }
}

// Call frequently from clock render loop (handles both buckets independently)
inline void updateBuckets(int hour24, int minute, int second) {
  unsigned long nowMs = millis();
  float dt = (float)(nowMs - lastBucketUpdateMs) / 1000.0f;
  lastBucketUpdateMs = nowMs;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.08f) dt = 0.08f;

  syncBucketWithTime(waterBuckets[BUCKET_LEFT], hour24, second);
  syncBucketWithTime(waterBuckets[BUCKET_RIGHT], minute, second);

  stepBucketPhysics(waterBuckets[BUCKET_LEFT], dt, nowMs);
  stepBucketPhysics(waterBuckets[BUCKET_RIGHT], dt, nowMs);

  renderBucketFrame(waterBuckets[BUCKET_LEFT], nowMs);
  renderBucketFrame(waterBuckets[BUCKET_RIGHT], nowMs);
}

// Write one 4-stage PWM phase (0..3) into full Panel 0 (cols 0..7) and Panel 7 (cols 56..63).
inline void applyBucketsToScreen(int pwmPhase, byte *screenBuf, int numMax) {
  uint8_t thresh = BUCKET_PWM_ORDER[pwmPhase & 3];
  uint8_t maxStage = bucketNightDimCap ? 3 : BUCKET_PWM_STAGES; // Cap at 75% when HW intensity is 0

  // Left bucket -> Panel 0 (cols 0..7)
  const WaterBucket &bl = waterBuckets[BUCKET_LEFT];
  for (int x = 0; x < BUCKET_SIZE; x++) {
    byte colByte = 0;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      uint8_t lvl = bl.buf[y][x];
      if (lvl > maxStage) lvl = maxStage;
      if (lvl > thresh) {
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
      uint8_t lvl = br.buf[y][x];
      if (lvl > maxStage) lvl = maxStage;
      if (lvl > thresh) {
        colByte |= (byte)(1 << y);
      }
    }
    screenBuf[rightOffset + x] = colByte;
  }
}

// Trigger a live test drip+drop+splash without altering the displayed clock time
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

// Trigger overflow brimming shimmer + diagonal swirl drain, then restore current time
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
