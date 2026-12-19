#ifndef BUCKETS_H
#define BUCKETS_H

#include <Arduino.h>
#include <math.h>

// =======================================================================
// Dual Full 8x8 Overlapping Multi-Drop Water Physics Engine
//
// Exact 64-column layout (full 6-panel clock preserved, full 8x8 buckets):
//   Panel 0 Left  (cols 0..7):   Full 8x8 1-Minute Bucket (0..59 sec)
//   Panels 1..6   (cols 8..55):  HH:MM:SS (dig6x8, untouched!)
//   Panel 7 Right (cols 56..63): Full 8x8 1-Minute Bucket (0..59 sec)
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
// Key Physics Features:
//   - Independent overlapping drop pool (new drop EVERY second, never waits!)
//   - Full unhurried timings: 420ms faucet swell, g=22 rows/s^2, rich crown splash
//   - Real collisions:
//       * Falling drop + Falling drop (same col) -> Merge into Super-Drop (higher mass!)
//       * Falling drop + Rising splash droplet   -> Mid-air shatter micro-spray!
//       * Adjacent pass near splash droplet      -> Glancing outward brush impulse
//   - Additive continuous 1D wave field (real ripple superposition!)
//   - Guaranteed different random top columns on Left vs Right (esp_random seed)
//   - Continuous bottom-to-top rising air bubbles (zero water blinking!)
//   - Slowed smooth previous top-to-bottom swirl drain at :00 (~3.1s total):
//       HOLD (0.5s steady) -> smooth top-to-bottom swirl drain (2.6s)
// =======================================================================

#define BUCKET_LEFT             0
#define BUCKET_RIGHT            1
#define BUCKET_SIZE             8
#define BUCKET_WATER_COLS       8
#define BUCKET_PWM_STAGES       4
#define BUCKET_MAX_VALUE        60

#define BUCKET_MAX_DROPS        4
#define BUCKET_MAX_SPLASH       12
#define BUCKET_MAX_BUBBLES      5
#define BUCKET_MAX_CRATERS      3

#define BUCKET_DRIP_BUILD_MS    420UL
#define BUCKET_GRAVITY          22.0f   // rows / s^2
#define BUCKET_SPLASH_GRAVITY   30.0f   // rows / s^2

// Slowed previous smooth drain timeline (seconds)
#define DRAIN_HOLD_END          0.50f   // Brief calm steady full hold (no blink)
#define DRAIN_DURATION_SEC      2.60f   // Slow, silky top-to-bottom swirl drain
#define DRAIN_TOTAL_SEC         (DRAIN_HOLD_END + DRAIN_DURATION_SEC)

struct WaterDrop {
  bool active;
  bool building;              // True during 420ms faucet swell at y = 0
  unsigned long buildStartMs;
  int x;                      // Column 0..7
  float y;                    // Row 0..7
  float vy;                   // Downward speed (rows/s)
  int mass;                   // 1 = normal, 2..3 = merged Super-Drop
  int targetValue;            // Water level applied on impact
  bool drainAfter;            // True if this drop triggers :00 rollover drain
};

struct SplashDrop {
  bool active;
  bool isMicroSpray;          // True for mid-air collision fragments
  float x;
  float y;
  float vx;
  float vy;
  float life;
  float maxLife;
};

struct WaterBubble {
  bool active;
  float x;
  float y;
  float vy;                   // Negative (bottom -> top)
  float wobblePhase;
  float life;
};

struct ImpactCrater {
  bool active;
  int x;
  int y;
  int width;                  // 0 = single col, 1 = wider Super-Drop dent
  float life;
};

struct WaterBucket {
  int maxValue;               // 60 seconds
  bool initialized;

  int displayValue;           // Calm water level currently rendered
  int lastTimeValue;          // Last observed second from clock
  int lastDropX;              // Last column chosen (avoids back-to-back repeat)

  // Rollover / Test Drain state (independent so drops keep animating cleanly!)
  bool drainActive;
  bool testModeDrain;
  float drainElapsed;         // 0.0 -> DRAIN_TOTAL_SEC

  // Overlapping independent particle pools
  WaterDrop drops[BUCKET_MAX_DROPS];
  SplashDrop splash[BUCKET_MAX_SPLASH];
  WaterBubble bubbles[BUCKET_MAX_BUBBLES];
  ImpactCrater craters[BUCKET_MAX_CRATERS];
  unsigned long nextAmbientBubbleMs;

  // Shared additive 1D wave field (real ripple superposition!)
  float ripplePos[BUCKET_WATER_COLS];
  float rippleVel[BUCKET_WATER_COLS];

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
static const uint8_t BUCKET_PWM_ORDER[BUCKET_PWM_STAGES] = {0, 2, 1, 3};

inline int bucketClampInt(int v, int lo, int hi) {
  if (v < lo) return lo;
  if (v > hi) return hi;
  return v;
}

inline void resetBucketPools(WaterBucket &b) {
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) b.drops[i].active = false;
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) b.splash[i].active = false;
  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) b.bubbles[i].active = false;
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) b.craters[i].active = false;
}

inline void resetBucketRipple(WaterBucket &b) {
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.ripplePos[x] = 0.0f;
    b.rippleVel[x] = 0.0f;
  }
}

inline void initBucket(WaterBucket &b) {
  b.maxValue = BUCKET_MAX_VALUE;
  b.initialized = false;
  b.displayValue = 0;
  b.lastTimeValue = -1;
  b.lastDropX = -1;
  b.drainActive = false;
  b.testModeDrain = false;
  b.drainElapsed = 0.0f;
  b.nextAmbientBubbleMs = millis() + (unsigned long)random(900, 1800);
  resetBucketPools(b);
  resetBucketRipple(b);
  memset(b.buf, 0, sizeof(b.buf));
}

inline void initBuckets() {
#if defined(ESP32)
  randomSeed(esp_random());
#else
  randomSeed(micros());
#endif
  initBucket(waterBuckets[BUCKET_LEFT]);
  initBucket(waterBuckets[BUCKET_RIGHT]);
  lastBucketUpdateMs = millis();
}

// Convert seconds (0..60) into uniform full rows + partial row stage (0..3).
//   Total uniform units = 8 rows x 4 stages = 32 steps (zero checkerboard flicker).
inline void computeBucketFill(const WaterBucket &b, int value, int &fullRows, int &remStage) {
  value = bucketClampInt(value, 0, b.maxValue);
  int units = (value * (BUCKET_SIZE * BUCKET_PWM_STAGES) + (b.maxValue / 2)) / b.maxValue;
  units = bucketClampInt(units, 0, BUCKET_SIZE * BUCKET_PWM_STAGES);
  fullRows = units / BUCKET_PWM_STAGES;
  remStage = units % BUCKET_PWM_STAGES;
}

// Row index (0 = top, 7 = bottom) where a falling drop collides with the water.
inline float getBucketSurfaceRow(const WaterBucket &b, int value) {
  int fullRows = 0, remStage = 0;
  computeBucketFill(b, value, fullRows, remStage);
  int topRow;
  if (fullRows == 0 && remStage == 0) {
    topRow = 7; // Bucket empty -> bottom floor
  } else if (fullRows >= BUCKET_SIZE) {
    topRow = 0; // Bucket full -> top surface
  } else {
    topRow = (remStage > 0) ? (7 - fullRows) : (8 - fullRows);
  }
  return (float)bucketClampInt(topRow, 0, 7);
}

// Pick a random top column avoiding both this bucket's previous drop and an optional
// forbidden column (guarantees Left & Right drop from different columns).
inline int pickBucketDropCol(const WaterBucket &b, int forbiddenCol) {
  int candidates[BUCKET_WATER_COLS];
  int count = 0;
  for (int c = 0; c < BUCKET_WATER_COLS; c++) {
    if (c == b.lastDropX) continue;
    if (forbiddenCol >= 0 && c == forbiddenCol) continue;
    candidates[count++] = c;
  }
  if (count <= 0) return random(0, BUCKET_WATER_COLS);
  return candidates[random(0, count)];
}

inline void spawnSplashDot(WaterBucket &b, float x, float y, float vx, float vy, float life, bool isMicro) {
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    if (!b.splash[i].active) {
      SplashDrop &p = b.splash[i];
      p.active = true;
      p.isMicroSpray = isMicro;
      p.x = x;
      p.y = y;
      p.vx = vx;
      p.vy = vy;
      p.maxLife = life;
      p.life = life;
      return;
    }
  }
}

inline void spawnBucketBubble(WaterBucket &b, int preferredX, float startY) {
  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    if (!b.bubbles[i].active) {
      WaterBubble &ub = b.bubbles[i];
      ub.active = true;
      int bx = preferredX + random(-1, 2);
      ub.x = (float)bucketClampInt(bx, 0, BUCKET_WATER_COLS - 1);
      ub.y = startY;
      ub.vy = -(1.5f + (float)random(0, 13) * 0.1f); // 1.5..2.7 rows/s bottom->top
      ub.wobblePhase = (float)random(0, 628) * 0.01f;
      ub.life = 5.0f;
      return;
    }
  }
}

inline void spawnCrater(WaterBucket &b, int x, int y, int mass) {
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
    if (!b.craters[i].active) {
      b.craters[i].active = true;
      b.craters[i].x = bucketClampInt(x, 0, BUCKET_WATER_COLS - 1);
      b.craters[i].y = bucketClampInt(y, 0, BUCKET_SIZE - 1);
      b.craters[i].width = (mass >= 2) ? 1 : 0;
      b.craters[i].life = (mass >= 2) ? 0.16f : 0.10f;
      return;
    }
  }
}

inline void beginBucketDrain(WaterBucket &b, bool isTest) {
  b.drainActive = true;
  b.testModeDrain = isTest;
  b.drainElapsed = 0.0f;
}

// Spawn an independent overlapping drop (never cancels or waits for existing drops!)
inline int spawnWaterDrop(WaterBucket &b, int targetVal, bool drainAfter, int forbiddenCol,
                          bool skipBuild = false, int forcedCol = -1, float startY = 0.0f,
                          float startVy = 1.8f, int mass = 1) {
  int slot = -1;
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    if (!b.drops[i].active) {
      slot = i;
      break;
    }
  }
  // If pool is completely full, recycle the oldest falling drop safely
  if (slot < 0) {
    slot = 0;
    float lowestY = -10.0f;
    for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
      if (b.drops[i].y > lowestY) {
        lowestY = b.drops[i].y;
        slot = i;
      }
    }
  }

  int col = (forcedCol >= 0) ? bucketClampInt(forcedCol, 0, BUCKET_WATER_COLS - 1)
                             : pickBucketDropCol(b, forbiddenCol);
  b.lastDropX = col;

  WaterDrop &d = b.drops[slot];
  d.active = true;
  d.building = !skipBuild;
  d.buildStartMs = millis();
  d.x = col;
  d.y = startY;
  d.vy = startVy;
  d.mass = mass;
  d.targetValue = bucketClampInt(targetVal, 0, b.maxValue);
  d.drainAfter = drainAfter;
  return col;
}

inline void handleDropImpact(WaterBucket &b, const WaterDrop &d) {
  float surfY = b.drainActive ? 6.0f : getBucketSurfaceRow(b, b.displayValue);
  int impactRow = bucketClampInt((int)roundf(surfY), 0, 7);
  int m = (d.mass > 3) ? 3 : d.mass;

  // Update water height (unless currently draining; drain restores real clock second at end)
  if (!b.drainActive && d.targetValue > b.displayValue) {
    b.displayValue = d.targetValue;
  }

  // Trigger brief surface crater
  spawnCrater(b, d.x, impactRow, m);

  // ADD impulse to shared continuous 1D wave field (real ripple superposition!)
  float power = 1.0f + (float)(m - 1) * 0.65f;
  b.ripplePos[d.x] -= 0.85f * power;
  b.rippleVel[d.x] -= 3.6f * power;
  if (d.x > 0) b.rippleVel[d.x - 1] += 2.1f * power;
  if (d.x < BUCKET_WATER_COLS - 1) b.rippleVel[d.x + 1] += 2.1f * power;

  // Rich crown splash droplets (bigger & taller for merged Super-Drop!)
  int splashCount = (m >= 2) ? random(5, 7) : random(3, 5);
  for (int i = 0; i < splashCount; i++) {
    float dir = (i % 2 == 0) ? -1.0f : 1.0f;
    float spread = (1.6f + (float)random(0, 18) * 0.1f) * (m >= 2 ? 1.25f : 1.0f);
    float upVel = -(5.4f + (float)random(0, 30) * 0.1f) * (m >= 2 ? 1.2f : 1.0f);
    float life = 0.52f + (float)random(0, 18) * 0.01f;
    spawnSplashDot(b, (float)d.x, surfY - 0.3f, dir * spread, upVel, life, false);
  }

  // Trap rising air bubbles under the surface when bucket has depth
  if (!b.drainActive) {
    int fullRows = 0, remStage = 0;
    computeBucketFill(b, b.displayValue, fullRows, remStage);
    int depthRows = fullRows + (remStage > 0 ? 1 : 0);
    if (depthRows >= 2) {
      spawnBucketBubble(b, d.x, 7.0f);
      if (m >= 2 && depthRows >= 3) {
        spawnBucketBubble(b, d.x, 6.2f);
      }
    }
  }

  // Rollover trigger at :59 -> :00
  if (d.drainAfter && !b.drainActive) {
    b.displayValue = b.maxValue;
    beginBucketDrain(b, false);
  }
}

// Resolve real-time collisions between overlapping drops and mid-air splash droplets
inline void resolveDropCollisions(WaterBucket &b) {
  // 1) Falling Drop + Falling Drop (same column) -> Merge into heavier Super-Drop!
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    WaterDrop &a = b.drops[i];
    if (!a.active || a.building) continue;

    for (int j = i + 1; j < BUCKET_MAX_DROPS; j++) {
      WaterDrop &c = b.drops[j];
      if (!c.active || c.building) continue;

      if (a.x == c.x && fabsf(a.y - c.y) < 0.85f) {
        int newMass = a.mass + c.mass;
        if (newMass > 3) newMass = 3;
        float combinedVy = ((float)a.mass * a.vy + (float)c.mass * c.vy) / (float)(a.mass + c.mass);
        a.y = ((float)a.mass * a.y + (float)c.mass * c.y) / (float)(a.mass + c.mass);
        a.vy = combinedVy + 0.8f; // heavier drop cuts through air faster
        a.mass = newMass;
        if (c.targetValue > a.targetValue) a.targetValue = c.targetValue;
        a.drainAfter = a.drainAfter || c.drainAfter;
        c.active = false;

        // Tiny glancing fusion spray on merge!
        spawnSplashDot(b, (float)a.x, a.y, -2.5f, -2.0f, 0.32f, true);
        spawnSplashDot(b, (float)a.x, a.y,  2.5f, -2.0f, 0.32f, true);
      }
    }
  }

  // 2) Falling Drop + Rising Splash Droplet -> Mid-air shatter micro-spray!
  // 3) Adjacent column pass -> Glancing outward brush impulse
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    WaterDrop &d = b.drops[i];
    if (!d.active || d.building) continue;

    for (int k = 0; k < BUCKET_MAX_SPLASH; k++) {
      SplashDrop &p = b.splash[k];
      if (!p.active || p.isMicroSpray) continue;

      float dx = fabsf((float)d.x - p.x);
      float dy = fabsf(d.y - p.y);

      if (dx < 0.65f && dy < 0.75f) {
        // Direct mid-air hit -> shatter splash dot into 2-3 fast micro-spray fragments!
        float hitX = p.x;
        float hitY = p.y;
        p.active = false;
        d.vy *= 0.86f; // slight drag from collision

        int frags = random(2, 4);
        for (int f = 0; f < frags; f++) {
          float dir = (f % 2 == 0) ? -1.0f : 1.0f;
          float vx = dir * (2.6f + (float)random(0, 19) * 0.1f);
          float vy = -(1.5f + (float)random(0, 26) * 0.1f);
          float life = 0.36f + (float)random(0, 14) * 0.01f;
          spawnSplashDot(b, hitX, hitY, vx, vy, life, true);
        }
      } else if (dx < 1.35f && dy < 0.45f) {
        // Glancing side brush nudges smaller droplet outward
        p.vx += (p.x >= (float)d.x) ? 1.5f : -1.5f;
      }
    }
  }
}

inline void stepBucketRipple(WaterBucket &b, float dt) {
  float nextPos[BUCKET_WATER_COLS];
  const float tension = 30.0f;
  const float damping = 3.1f;
  const float spread = 22.0f;

  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    float accel = -tension * b.ripplePos[x] - damping * b.rippleVel[x];
    float left = (x > 0) ? b.ripplePos[x - 1] : b.ripplePos[x];
    float right = (x < BUCKET_WATER_COLS - 1) ? b.ripplePos[x + 1] : b.ripplePos[x];
    accel += spread * ((left - b.ripplePos[x]) + (right - b.ripplePos[x]));

    b.rippleVel[x] += accel * dt;
    nextPos[x] = b.ripplePos[x] + b.rippleVel[x] * dt;
    // Clamp extreme wave spikes after multiple stacked drops
    if (nextPos[x] > 1.8f) nextPos[x] = 1.8f;
    if (nextPos[x] < -1.8f) nextPos[x] = -1.8f;
  }
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.ripplePos[x] = nextPos[x];
  }
}

inline void stepBucketBubbles(WaterBucket &b, float dt, unsigned long nowMs) {
  int fullRows = 0, remStage = 0;
  computeBucketFill(b, b.displayValue, fullRows, remStage);
  int depthRows = fullRows + (remStage > 0 ? 1 : 0);
  float surfaceY = getBucketSurfaceRow(b, b.displayValue);

  // Continuous ambient bottom-to-top bubbles whenever water is at least 2 rows deep
  if (!b.drainActive && depthRows >= 2 && (long)(nowMs - b.nextAmbientBubbleMs) >= 0) {
    spawnBucketBubble(b, random(0, BUCKET_WATER_COLS), 7.0f);
    b.nextAmbientBubbleMs = nowMs + (unsigned long)random(900, 1800);
  }

  for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
    WaterBubble &ub = b.bubbles[i];
    if (!ub.active) continue;
    ub.y += ub.vy * dt;
    ub.wobblePhase += dt * 6.5f;
    ub.life -= dt;
    if (ub.life <= 0.0f || ub.y <= surfaceY || depthRows < 2 || b.drainActive) {
      ub.active = false;
    }
  }
}

inline void stepBucketPhysics(WaterBucket &b, float dt, unsigned long nowMs) {
  // 1) Update rollover smooth drain timeline (~3.1s total)
  if (b.drainActive) {
    b.drainElapsed += dt;
    if (b.drainElapsed >= DRAIN_TOTAL_SEC) {
      b.drainActive = false;
      b.drainElapsed = 0.0f;
      if (b.testModeDrain) {
        b.testModeDrain = false;
        b.displayValue = (b.lastTimeValue >= 0) ? b.lastTimeValue : 0;
      } else {
        // Smoothly catch up to actual live second when drain finishes
        b.displayValue = (b.lastTimeValue >= 0) ? b.lastTimeValue : 0;
      }
      resetBucketRipple(b);
    }
  }

  // 2) Step all active hanging/falling drops independently
  float surfY = b.drainActive ? 6.0f : getBucketSurfaceRow(b, b.displayValue);
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    WaterDrop &d = b.drops[i];
    if (!d.active) continue;
    if (d.building) {
      if ((nowMs - d.buildStartMs) >= BUCKET_DRIP_BUILD_MS) {
        d.building = false;
        d.y = 0.0f;
        d.vy = 1.8f;
      }
    } else {
      d.vy += BUCKET_GRAVITY * dt;
      d.y += d.vy * dt;
      if (d.y >= surfY) {
        WaterDrop copy = d;
        d.active = false;
        handleDropImpact(b, copy);
        surfY = b.drainActive ? 6.0f : getBucketSurfaceRow(b, b.displayValue);
      }
    }
  }

  // 3) Step splash & micro-spray particles
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    SplashDrop &p = b.splash[i];
    if (!p.active) continue;
    p.vy += BUCKET_SPLASH_GRAVITY * dt;
    p.x += p.vx * dt;
    p.y += p.vy * dt;
    p.life -= dt;

    // Soft wall bounce off left & right panel edges
    if (p.x < 0.0f) {
      p.x = 0.0f;
      p.vx = fabsf(p.vx) * 0.55f;
    } else if (p.x > (float)(BUCKET_WATER_COLS - 1)) {
      p.x = (float)(BUCKET_WATER_COLS - 1);
      p.vx = -fabsf(p.vx) * 0.55f;
    }

    if (p.life <= 0.0f || (p.vy > 0.0f && p.y >= surfY + 0.15f)) {
      p.active = false;
    }
  }

  // 4) Resolve mid-air drop-to-drop merges & drop-to-splash shatters!
  resolveDropCollisions(b);

  // 5) Step impact craters, continuous additive wave field, & rising bubbles
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
    if (!b.craters[i].active) continue;
    b.craters[i].life -= dt;
    if (b.craters[i].life <= 0.0f) b.craters[i].active = false;
  }

  stepBucketRipple(b, dt);
  stepBucketBubbles(b, dt, nowMs);
}

// Compute 3D depth-gradient water brightness for a completed row:
//   Top meniscus row -> Stage 4 (100% bright catch-light)
//   Upper-mid rows   -> Stage 3 (75%)
//   Deep bottom rows -> Stage 2 (50%)
inline uint8_t getDepthShadedStage(int depthFromSurface) {
  if (depthFromSurface <= 0) return 4;
  if (depthFromSurface <= 2) return 3;
  return 2;
}

// Calm, blink-free water body with uniform row stages
inline void drawBaseWater(WaterBucket &b, int val) {
  memset(b.buf, 0, sizeof(b.buf));

  int fullRows = 0, remStage = 0;
  computeBucketFill(b, val, fullRows, remStage);

  int topFullRow = 7 - (fullRows - 1);
  for (int r = 0; r < fullRows && r < BUCKET_SIZE; r++) {
    int y = 7 - r;
    int depthFromSurf = (y - topFullRow) + (remStage > 0 ? 1 : 0);
    uint8_t rowStage = getDepthShadedStage(depthFromSurf);
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      b.buf[y][x] = rowStage;
    }
  }

  if (remStage > 0 && fullRows < BUCKET_SIZE) {
    int y = 7 - fullRows;
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      b.buf[y][x] = (uint8_t)remStage;
    }
  }
}

// Render the previous smooth top-to-bottom swirl drain at a slower, calmer speed (~3.1s total)
inline void renderDrainFrame(WaterBucket &b) {
  memset(b.buf, 0, sizeof(b.buf));
  float t = b.drainElapsed;

  if (t < DRAIN_HOLD_END) {
    // Brief calm steady full glow before draining (no blink)
    drawBaseWater(b, b.maxValue);
    return;
  }

  float p = (t - DRAIN_HOLD_END) / DRAIN_DURATION_SEC; // 0.0 -> 1.0 over 2.6s
  if (p > 1.0f) p = 1.0f;

  // Exact previous smooth top-to-bottom swirl drain converging toward bottom center
  const int center = BUCKET_WATER_COLS / 2;
  for (int y = 0; y < BUCKET_SIZE; y++) {
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      float swirlOffset = (float)abs(x - center) * 0.05f;
      float rowThreshold = ((float)(y + 1) / (float)BUCKET_SIZE) * 0.85f + swirlOffset;
      float remain = rowThreshold - p;
      if (remain > 0.20f) {
        b.buf[y][x] = getDepthShadedStage(y - (int)(p * 6.0f));
      } else if (remain > 0.12f) {
        b.buf[y][x] = 3;
      } else if (remain > 0.06f) {
        b.buf[y][x] = 2;
      } else if (remain > 0.0f) {
        b.buf[y][x] = 1;
      }
    }
  }
}

inline void renderBucketFrame(WaterBucket &b, unsigned long nowMs) {
  if (b.drainActive) {
    renderDrainFrame(b);
  } else {
    drawBaseWater(b, b.displayValue);

    // Overlay continuous bottom-to-top rising air bubbles
    for (int i = 0; i < BUCKET_MAX_BUBBLES; i++) {
      const WaterBubble &ub = b.bubbles[i];
      if (!ub.active) continue;
      int bx = bucketClampInt((int)roundf(ub.x + sinf(ub.wobblePhase) * 0.40f), 0, BUCKET_WATER_COLS - 1);
      int by = bucketClampInt((int)roundf(ub.y), 0, BUCKET_SIZE - 1);
      if (b.buf[by][bx] >= 3) {
        b.buf[by][bx] = 1; // crisp air pocket inside bright water
      } else if (b.buf[by][bx] > 0) {
        b.buf[by][bx] = BUCKET_PWM_STAGES; // crisp bright bubble inside dim water
      }
    }

    // Overlay continuous additive 1D surface ripple (real superposition!)
    int surfY = (int)roundf(getBucketSurfaceRow(b, b.displayValue));
    for (int x = 0; x < BUCKET_WATER_COLS; x++) {
      float amp = b.ripplePos[x];
      if (amp > 0.18f) {
        int crestY = surfY - 1;
        if (crestY >= 0 && crestY < BUCKET_SIZE) {
          uint8_t crestLvl = (amp > 0.65f) ? 4 : ((amp > 0.42f) ? 3 : ((amp > 0.25f) ? 2 : 1));
          if (crestLvl > b.buf[crestY][x]) b.buf[crestY][x] = crestLvl;
        }
        if (amp > 1.05f && surfY >= 2) {
          // Strong superposed peak shoots an extra pixel higher!
          int peakY = surfY - 2;
          if (b.buf[peakY][x] < 2) b.buf[peakY][x] = 2;
        }
        if (b.buf[surfY][x] < BUCKET_PWM_STAGES) b.buf[surfY][x] = BUCKET_PWM_STAGES;
      } else if (amp < -0.22f) {
        if (b.buf[surfY][x] > 1) {
          b.buf[surfY][x] = (amp < -0.60f) ? 1 : (uint8_t)(b.buf[surfY][x] - 1);
        }
      }
    }

    // Overlay brief impact craters
    for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
      const ImpactCrater &cr = b.craters[i];
      if (!cr.active) continue;
      if (b.buf[cr.y][cr.x] > 1) b.buf[cr.y][cr.x] = 1;
      if (cr.width > 0) {
        if (cr.x > 0 && b.buf[cr.y][cr.x - 1] > 2) b.buf[cr.y][cr.x - 1] = 2;
        if (cr.x < BUCKET_WATER_COLS - 1 && b.buf[cr.y][cr.x + 1] > 2) b.buf[cr.y][cr.x + 1] = 2;
      }
    }
  }

  // Always overlay overlapping hanging/falling drops (even during drain!)
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    const WaterDrop &d = b.drops[i];
    if (!d.active) continue;
    if (d.building) {
      unsigned long elapsed = nowMs - d.buildStartMs;
      uint8_t stage = (elapsed < 105UL) ? 1 : ((elapsed < 210UL) ? 2 : ((elapsed < 315UL) ? 3 : 4));
      if (stage > b.buf[0][d.x]) b.buf[0][d.x] = stage;
    } else {
      int dy = (int)roundf(d.y);
      if (dy >= 0 && dy < BUCKET_SIZE) {
        b.buf[dy][d.x] = BUCKET_PWM_STAGES; // bright 100% head
      }
      if (d.mass >= 2) {
        // Merged Super-Drop: heavier elongated 2-pixel bright core!
        int bodyY = dy - 1;
        if (bodyY >= 0 && bodyY < BUCKET_SIZE) b.buf[bodyY][d.x] = BUCKET_PWM_STAGES;
        int trailY = dy - 2;
        if (trailY >= 0 && trailY < BUCKET_SIZE && b.buf[trailY][d.x] < 2) b.buf[trailY][d.x] = 2;
      } else {
        int trail1 = dy - 1;
        if (trail1 >= 0 && trail1 < BUCKET_SIZE && b.buf[trail1][d.x] < 2) {
          b.buf[trail1][d.x] = (d.vy > 6.5f) ? 2 : 1;
        }
        if (d.vy > 10.5f) {
          int trail2 = dy - 2;
          if (trail2 >= 0 && trail2 < BUCKET_SIZE && b.buf[trail2][d.x] < 1) {
            b.buf[trail2][d.x] = 1;
          }
        }
      }
    }
  }

  // Overlay crown splash droplets & mid-air collision micro-spray
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    const SplashDrop &p = b.splash[i];
    if (!p.active) continue;
    int px = bucketClampInt((int)roundf(p.x), 0, BUCKET_WATER_COLS - 1);
    int py = (int)roundf(p.y);
    if (py >= 0 && py < BUCKET_SIZE) {
      float ratio = (p.maxLife > 0.0f) ? (p.life / p.maxLife) : 0.0f;
      uint8_t lvl = p.isMicroSpray
                      ? ((ratio > 0.55f) ? 3 : ((ratio > 0.25f) ? 2 : 1))
                      : ((ratio > 0.70f) ? 4 : ((ratio > 0.42f) ? 3 : ((ratio > 0.20f) ? 2 : 1)));
      if (lvl > b.buf[py][px]) b.buf[py][px] = lvl;
    }
  }
}

inline int syncBucketWithSecond(WaterBucket &b, int currentSec, int forbiddenCol) {
  currentSec = bucketClampInt(currentSec, 0, b.maxValue - 1);

  if (!b.initialized) {
    // First boot / wake: initialize silently without a drop storm
    b.initialized = true;
    b.lastTimeValue = currentSec;
    b.displayValue = currentSec;
    return -1;
  }

  if (currentSec == b.lastTimeValue) {
    return -1;
  }

  int prev = b.lastTimeValue;
  b.lastTimeValue = currentSec;

  // Rollover (59 -> 0): spawn final drop that fills 100% and begins smooth drain!
  if (prev == b.maxValue - 1 && currentSec == 0) {
    return spawnWaterDrop(b, b.maxValue, true, forbiddenCol);
  }

  // Normal +1..+2 second tick: ALWAYS spawn a brand-new independent drop (NO waiting!)
  int diff = currentSec - prev;
  if (diff > 0 && diff <= 2) {
    return spawnWaterDrop(b, currentSec, false, forbiddenCol);
  }

  // Large jump (e.g., NTP resync / carousel return): snap cleanly
  b.displayValue = currentSec;
  b.drainActive = false;
  b.testModeDrain = false;
  b.drainElapsed = 0.0f;
  resetBucketPools(b);
  resetBucketRipple(b);
  return -1;
}

// Call frequently from clock render loop. Both buckets track `second` (0..59)
// and spawn overlapping drops from different random columns every second.
inline void updateBuckets(int /*hour24*/, int /*minute*/, int second) {
  unsigned long nowMs = millis();
  float dt = (float)(nowMs - lastBucketUpdateMs) / 1000.0f;
  lastBucketUpdateMs = nowMs;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.08f) dt = 0.08f;

  // Spawn Left first, then Right avoiding Left's column on this second tick
  int leftSpawnCol = syncBucketWithSecond(waterBuckets[BUCKET_LEFT], second, -1);
  syncBucketWithSecond(waterBuckets[BUCKET_RIGHT], second, leftSpawnCol);

  stepBucketPhysics(waterBuckets[BUCKET_LEFT], dt, nowMs);
  stepBucketPhysics(waterBuckets[BUCKET_RIGHT], dt, nowMs);

  renderBucketFrame(waterBuckets[BUCKET_LEFT], nowMs);
  renderBucketFrame(waterBuckets[BUCKET_RIGHT], nowMs);
}

// Write one 4-stage PWM phase (0..3) into full Panel 0 (cols 0..7) and Panel 7 (cols 56..63).
inline void applyBucketsToScreen(int pwmPhase, byte *screenBuf, int numMax) {
  uint8_t thresh = BUCKET_PWM_ORDER[pwmPhase & 3];
  uint8_t maxStage = bucketNightDimCap ? 3 : BUCKET_PWM_STAGES; // Cap at 75% when HW intensity is 0

  const WaterBucket &bl = waterBuckets[BUCKET_LEFT];
  for (int x = 0; x < BUCKET_SIZE; x++) {
    byte colByte = 0;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      uint8_t lvl = bl.buf[y][x];
      if (lvl > maxStage) lvl = maxStage;
      if (lvl > thresh) colByte |= (byte)(1 << y);
    }
    screenBuf[x] = colByte;
  }

  int rightOffset = (numMax - 1) * 8;
  const WaterBucket &br = waterBuckets[BUCKET_RIGHT];
  for (int x = 0; x < BUCKET_SIZE; x++) {
    byte colByte = 0;
    for (int y = 0; y < BUCKET_SIZE; y++) {
      uint8_t lvl = br.buf[y][x];
      if (lvl > maxStage) lvl = maxStage;
      if (lvl > thresh) colByte |= (byte)(1 << y);
    }
    screenBuf[rightOffset + x] = colByte;
  }
}

// Trigger an overlapping live test drop from different random columns
inline void triggerBucketTestDrop(int side) {
  int leftCol = -1;
  if (side == BUCKET_LEFT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_LEFT];
    leftCol = spawnWaterDrop(b, b.displayValue, false, -1);
  }
  if (side == BUCKET_RIGHT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_RIGHT];
    int avoid = (leftCol >= 0) ? leftCol : waterBuckets[BUCKET_LEFT].lastDropX;
    spawnWaterDrop(b, b.displayValue, false, avoid);
  }
}

// Demo a guaranteed mid-air Super-Drop merge (two drops colliding in the same column!)
inline void triggerBucketTestCollision(int side) {
  int leftCol = -1;
  if (side == BUCKET_LEFT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_LEFT];
    int col = pickBucketDropCol(b, -1);
    leftCol = col;
    spawnWaterDrop(b, b.displayValue, false, -1, true, col, 1.4f, 0.4f, 1);  // slower lower drop
    spawnWaterDrop(b, b.displayValue, false, -1, true, col, 0.0f, 5.2f, 1);  // faster drop catches & merges!
  }
  if (side == BUCKET_RIGHT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_RIGHT];
    int col = pickBucketDropCol(b, leftCol);
    spawnWaterDrop(b, b.displayValue, false, leftCol, true, col, 1.4f, 0.4f, 1);
    spawnWaterDrop(b, b.displayValue, false, leftCol, true, col, 0.0f, 5.2f, 1);
  }
}

// Trigger the full slow 4-phase ~3.3s smooth drain animation, then restore live second
inline void triggerBucketTestDrain(int side) {
  if (side == BUCKET_LEFT || side == 2) {
    beginBucketDrain(waterBuckets[BUCKET_LEFT], true);
  }
  if (side == BUCKET_RIGHT || side == 2) {
    beginBucketDrain(waterBuckets[BUCKET_RIGHT], true);
  }
}

#endif // BUCKETS_H
