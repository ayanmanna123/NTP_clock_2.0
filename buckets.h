#ifndef BUCKETS_H
#define BUCKETS_H

#include <Arduino.h>
#include <math.h>

// =======================================================================
// Dual Full 8x8 Water-Drop & Rebound Jet Physics Engine
//
// Exact 64-column layout (full 6-panel clock preserved, full 8x8 side panels):
//   Panel 0 Left  (cols 0..7):   Glowing bottom water line (y=7) + drops
//   Panels 1..6   (cols 8..55):  HH:MM:SS (dig6x8, untouched!)
//   Panel 7 Right (cols 56..63): Glowing bottom water line (y=7) + drops
//
// Brightness model:
//   Side panel hardware CMD_INTENSITY is stepped slightly softer than the clock
//   (3/4 of active intensity when > 0; at hardware min 0, software PWM caps
//   peak stage to 3/4 = 75% so side panels stay softer than clock digits).
//   4 software-PWM stages (+ OFF):
//     0 = 0%   (OFF)
//     1 = 25%  (Stage 1 - Dim / Crater & Faint Ripple)
//     2 = 50%  (Stage 2 - Calm Bottom Water Line)
//     3 = 75%  (Stage 3 - Ripple Crest / Small Rebound Drop)
//     4 = 100% (Stage 4 - Falling Drop / Jet Tip)
//
// Exact visual sequence (Worthington Jet + Rebound Drop):
//   1. Every exact second, BOTH panels drop a new independent drop from
//      DIFFERENT random top columns (esp_random seed + cross-panel exclusion).
//   2. Quick faucet swell (280ms) -> smooth gravity fall (g=22 rows/s^2) + trail.
//   3. Impact on glowing bottom line (y=7): brief crater dip + expanding
//      horizontal ring ripple (additive wave superposition across cols 0..7!).
//   4. Central vertical water stem rises straight up from the ripple center
//      and thins at the neck (y=6 dim, y=5 bright).
//   5. ONE crisp small drop pinches off the top of the stem, shoots straight
//      upward (apex ~y=3, or ~y=1 for a merged Super-Drop), pauses naturally,
//      then falls back down for a gentle secondary ripple plop!
//   6. Mid-air collisions:
//        * Falling drop + Falling drop (same col) -> Merge into Super-Drop!
//        * Falling drop + Rising rebound drop     -> Mid-air shatter micro-spray!
// =======================================================================

#define BUCKET_LEFT             0
#define BUCKET_RIGHT            1
#define BUCKET_SIZE             8
#define BUCKET_WATER_COLS       8
#define BUCKET_PWM_STAGES       4
#define BUCKET_SURFACE_Y        7.0f    // Single glowing bottom water line
#define BUCKET_BASE_LINE_STAGE  2       // Steady calm 50% bottom line

#define BUCKET_MAX_DROPS        4
#define BUCKET_MAX_JETS         3
#define BUCKET_MAX_REBOUNDS     4
#define BUCKET_MAX_SPLASH       10
#define BUCKET_MAX_CRATERS      3

#define BUCKET_DRIP_BUILD_MS    280UL
#define BUCKET_GRAVITY          22.0f   // Main drop gravity (rows / s^2)
#define BUCKET_REBOUND_GRAVITY  20.0f   // Airy small rebound drop gravity (rows / s^2)
#define BUCKET_SPLASH_GRAVITY   30.0f   // Micro-spray gravity (rows / s^2)

// Worthington jet stem timeline (seconds after impact)
#define JET_CRATER_END          0.09f   // Brief crater dip before column pushes up
#define JET_RISE_END            0.18f   // Column rises to y=6
#define JET_PINCH_TIME          0.28f   // Column stretches to y=5 (neck thins) -> spawns small drop!
#define JET_END_TIME            0.46f   // Column retracts cleanly back into bottom line

struct WaterDrop {
  bool active;
  bool building;              // True during faucet swell at y = 0
  unsigned long buildStartMs;
  int x;                      // Column 0..7
  float y;                    // Row 0..7
  float vy;                   // Downward speed (rows/s)
  int mass;                   // 1 = normal, 2..3 = merged Super-Drop
};

struct WaterJet {
  bool active;
  int x;                      // Column 0..7
  float elapsed;              // Time since impact (seconds)
  int mass;                   // 1 = normal, 2+ = taller Super-Drop jet
  bool reboundSpawned;        // Ensures exactly ONE small drop pinches off upward
};

struct ReboundDrop {
  bool active;
  int x;                      // Column 0..7
  float y;                    // Moves upward (decreasing y), then falls back to y=7
  float vy;                   // Negative while rising, positive while falling back
  float age;                  // Time since pinch-off
};

struct SplashDrop {
  bool active;
  float x;
  float y;
  float vx;
  float vy;
  float life;
  float maxLife;
};

struct ImpactCrater {
  bool active;
  int x;
  int width;                  // 0 = single col, 1 = wider Super-Drop dent
  float life;
};

struct WaterBucket {
  bool initialized;
  int lastSecond;             // Last observed second from clock
  int lastDropX;              // Last column chosen (avoids back-to-back repeat)

  // Overlapping independent pools (no waiting between seconds!)
  WaterDrop drops[BUCKET_MAX_DROPS];
  WaterJet jets[BUCKET_MAX_JETS];
  ReboundDrop rebounds[BUCKET_MAX_REBOUNDS];
  SplashDrop splash[BUCKET_MAX_SPLASH];
  ImpactCrater craters[BUCKET_MAX_CRATERS];

  // Shared additive 1D wave field along bottom water line (real ripple superposition!)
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
  for (int i = 0; i < BUCKET_MAX_JETS; i++) b.jets[i].active = false;
  for (int i = 0; i < BUCKET_MAX_REBOUNDS; i++) b.rebounds[i].active = false;
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) b.splash[i].active = false;
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) b.craters[i].active = false;
}

inline void resetBucketRipple(WaterBucket &b) {
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.ripplePos[x] = 0.0f;
    b.rippleVel[x] = 0.0f;
  }
}

inline void initBucket(WaterBucket &b) {
  b.initialized = false;
  b.lastSecond = -1;
  b.lastDropX = -1;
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

inline void spawnSplashDot(WaterBucket &b, float x, float y, float vx, float vy, float life) {
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    if (!b.splash[i].active) {
      SplashDrop &p = b.splash[i];
      p.active = true;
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

inline void spawnCrater(WaterBucket &b, int x, int mass) {
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
    if (!b.craters[i].active) {
      b.craters[i].active = true;
      b.craters[i].x = bucketClampInt(x, 0, BUCKET_WATER_COLS - 1);
      b.craters[i].width = (mass >= 2) ? 1 : 0;
      b.craters[i].life = (mass >= 2) ? 0.14f : 0.09f;
      return;
    }
  }
}

inline void spawnWaterJet(WaterBucket &b, int x, int mass) {
  int slot = -1;
  for (int i = 0; i < BUCKET_MAX_JETS; i++) {
    if (!b.jets[i].active) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < BUCKET_MAX_JETS; i++) {
      if (b.jets[i].elapsed > oldest) {
        oldest = b.jets[i].elapsed;
        slot = i;
      }
    }
  }
  b.jets[slot].active = true;
  b.jets[slot].x = bucketClampInt(x, 0, BUCKET_WATER_COLS - 1);
  b.jets[slot].elapsed = 0.0f;
  b.jets[slot].mass = (mass > 3) ? 3 : mass;
  b.jets[slot].reboundSpawned = false;
}

inline void spawnReboundDrop(WaterBucket &b, int x, int mass) {
  int slot = -1;
  for (int i = 0; i < BUCKET_MAX_REBOUNDS; i++) {
    if (!b.rebounds[i].active) {
      slot = i;
      break;
    }
  }
  if (slot < 0) {
    slot = 0;
    float oldest = -1.0f;
    for (int i = 0; i < BUCKET_MAX_REBOUNDS; i++) {
      if (b.rebounds[i].age > oldest) {
        oldest = b.rebounds[i].age;
        slot = i;
      }
    }
  }
  ReboundDrop &rd = b.rebounds[slot];
  rd.active = true;
  rd.x = bucketClampInt(x, 0, BUCKET_WATER_COLS - 1);
  // Keep rebound drop compact (~2 dots above the bottom water line y=7):
  //   Normal drop (mass=1): y=6.0, vy=-6.3 -> apex right at row 5 (2 dots up!)
  //   Super-Drop  (mass>=2): y=5.6, vy=-7.0 -> apex around row 4.4 (~2.5 dots up)
  rd.y = (mass >= 2) ? 5.6f : 6.0f;
  rd.vy = (mass >= 2) ? -7.0f : -6.3f;
  rd.age = 0.0f;
}

// Spawn an independent overlapping drop (never cancels or waits for existing drops!)
inline int spawnWaterDrop(WaterBucket &b, int forbiddenCol,
                          bool skipBuild = false, int forcedCol = -1, float startY = 0.0f,
                          float startVy = 1.8f, int mass = 1) {
  int slot = -1;
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    if (!b.drops[i].active) {
      slot = i;
      break;
    }
  }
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
  return col;
}

inline void addRippleImpulse(WaterBucket &b, int col, float strength) {
  col = bucketClampInt(col, 0, BUCKET_WATER_COLS - 1);
  b.ripplePos[col] -= 0.80f * strength;
  b.rippleVel[col] -= 3.8f * strength;
  if (col > 0) b.rippleVel[col - 1] += 2.6f * strength;
  if (col < BUCKET_WATER_COLS - 1) b.rippleVel[col + 1] += 2.6f * strength;
}

inline void handleDropImpact(WaterBucket &b, const WaterDrop &d) {
  int m = (d.mass > 3) ? 3 : d.mass;
  float power = 1.0f + (float)(m - 1) * 0.65f;

  // 1) Brief center crater dip + expanding horizontal ring ripple
  spawnCrater(b, d.x, m);
  addRippleImpulse(b, d.x, power);

  // 2) Launch Worthington jet stem (which will pinch off ONE small drop upward!)
  spawnWaterJet(b, d.x, m);

  // 3) Side water spray fanning outward on EVERY drop impact!
  int splashCount = (m >= 2) ? random(4, 6) : random(2, 5);
  for (int i = 0; i < splashCount; i++) {
    float dir = (i % 2 == 0) ? -1.0f : 1.0f;
    float spread = (m >= 2) ? (2.4f + (float)random(0, 17) * 0.1f)
                            : (1.8f + (float)random(0, 17) * 0.1f);
    float upVel = (m >= 2) ? -(5.0f + (float)random(0, 23) * 0.1f)
                           : -(4.2f + (float)random(0, 21) * 0.1f);
    float life = (m >= 2) ? (0.50f + (float)random(0, 19) * 0.01f)
                          : (0.45f + (float)random(0, 16) * 0.01f);
    spawnSplashDot(b, (float)d.x, BUCKET_SURFACE_Y - 0.35f, dir * spread, upVel, life);
  }
}

// Resolve real-time collisions between overlapping drops and rising rebound drops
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
        a.vy = combinedVy + 0.8f;
        a.mass = newMass;
        c.active = false;

        spawnSplashDot(b, (float)a.x, a.y, -2.3f, -1.8f, 0.30f);
        spawnSplashDot(b, (float)a.x, a.y,  2.3f, -1.8f, 0.30f);
      }
    }
  }

  // 2) Falling Drop + Rising/Falling Small Rebound Drop (same column) -> Mid-air shatter!
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    WaterDrop &d = b.drops[i];
    if (!d.active || d.building) continue;

    for (int r = 0; r < BUCKET_MAX_REBOUNDS; r++) {
      ReboundDrop &rd = b.rebounds[r];
      if (!rd.active) continue;

      if (d.x == rd.x && fabsf(d.y - rd.y) < 0.80f) {
        float hitY = (d.y + rd.y) * 0.5f;
        rd.active = false;
        d.vy *= 0.86f;

        int frags = random(2, 4);
        for (int f = 0; f < frags; f++) {
          float dir = (f % 2 == 0) ? -1.0f : 1.0f;
          float vx = dir * (2.4f + (float)random(0, 18) * 0.1f);
          float vy = -(1.4f + (float)random(0, 22) * 0.1f);
          float life = 0.36f + (float)random(0, 14) * 0.01f;
          spawnSplashDot(b, (float)d.x, hitY, vx, vy, life);
        }
      }
    }
  }
}

inline void stepBucketRipple(WaterBucket &b, float dt) {
  float nextPos[BUCKET_WATER_COLS];
  const float tension = 28.0f;
  const float damping = 2.6f;   // Longer, silky outward ring travel
  const float spread = 24.0f;

  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    float accel = -tension * b.ripplePos[x] - damping * b.rippleVel[x];
    float left = (x > 0) ? b.ripplePos[x - 1] : b.ripplePos[x];
    float right = (x < BUCKET_WATER_COLS - 1) ? b.ripplePos[x + 1] : b.ripplePos[x];
    accel += spread * ((left - b.ripplePos[x]) + (right - b.ripplePos[x]));

    b.rippleVel[x] += accel * dt;
    nextPos[x] = b.ripplePos[x] + b.rippleVel[x] * dt;
    if (nextPos[x] > 1.6f) nextPos[x] = 1.6f;
    if (nextPos[x] < -1.6f) nextPos[x] = -1.6f;
  }
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.ripplePos[x] = nextPos[x];
  }
}

inline void stepBucketPhysics(WaterBucket &b, float dt, unsigned long nowMs) {
  // 1) Step falling / hanging drops
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    WaterDrop &d = b.drops[i];
    if (!d.active) continue;
    if (d.building) {
      if ((nowMs - d.buildStartMs) >= BUCKET_DRIP_BUILD_MS) {
        d.building = false;
        d.y = 0.0f;
        d.vy = 2.0f;
      }
    } else {
      d.vy += BUCKET_GRAVITY * dt;
      d.y += d.vy * dt;
      if (d.y >= BUCKET_SURFACE_Y) {
        WaterDrop copy = d;
        d.active = false;
        handleDropImpact(b, copy);
      }
    }
  }

  // 2) Step Worthington jet stems (rises -> pinches off ONE small drop upward -> retracts)
  for (int i = 0; i < BUCKET_MAX_JETS; i++) {
    WaterJet &j = b.jets[i];
    if (!j.active) continue;
    j.elapsed += dt;
    if (!j.reboundSpawned && j.elapsed >= JET_PINCH_TIME) {
      j.reboundSpawned = true;
      spawnReboundDrop(b, j.x, j.mass);
    }
    if (j.elapsed >= JET_END_TIME) {
      j.active = false;
    }
  }

  // 3) Step small upward rebound droplets (rise -> pause at apex -> fall back for soft plop!)
  for (int i = 0; i < BUCKET_MAX_REBOUNDS; i++) {
    ReboundDrop &rd = b.rebounds[i];
    if (!rd.active) continue;
    rd.age += dt;
    rd.vy += BUCKET_REBOUND_GRAVITY * dt;
    rd.y += rd.vy * dt;
    if (rd.vy > 0.0f && rd.y >= BUCKET_SURFACE_Y) {
      // Gentle secondary plop ripple when rebound drop rejoins the water line
      addRippleImpulse(b, rd.x, 0.35f);
      rd.active = false;
    }
  }

  // 4) Step delicate splash / mid-air collision micro-spray particles
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    SplashDrop &p = b.splash[i];
    if (!p.active) continue;
    p.vy += BUCKET_SPLASH_GRAVITY * dt;
    p.x += p.vx * dt;
    p.y += p.vy * dt;
    p.life -= dt;

    if (p.x < 0.0f) {
      p.x = 0.0f;
      p.vx = fabsf(p.vx) * 0.5f;
    } else if (p.x > (float)(BUCKET_WATER_COLS - 1)) {
      p.x = (float)(BUCKET_WATER_COLS - 1);
      p.vx = -fabsf(p.vx) * 0.5f;
    }

    if (p.life <= 0.0f || (p.vy > 0.0f && p.y >= BUCKET_SURFACE_Y)) {
      p.active = false;
    }
  }

  // 5) Resolve mid-air merges & drop-to-rebound shatters
  resolveDropCollisions(b);

  // 6) Step impact craters & expanding bottom-line ripple wave
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
    if (!b.craters[i].active) continue;
    b.craters[i].life -= dt;
    if (b.craters[i].life <= 0.0f) b.craters[i].active = false;
  }

  stepBucketRipple(b, dt);
}

inline void renderBucketFrame(WaterBucket &b, unsigned long nowMs) {
  memset(b.buf, 0, sizeof(b.buf));

  // 1) ONLY the bottom single line (y = 7) glows steadily (calm 50%, no filling!)
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    b.buf[7][x] = BUCKET_BASE_LINE_STAGE;
  }

  // 2) Expanding concentric ring ripple along y = 7 (with subtle crest lifting into y = 6)
  for (int x = 0; x < BUCKET_WATER_COLS; x++) {
    float amp = b.ripplePos[x];
    if (amp > 0.16f) {
      uint8_t baseLvl = (amp > 0.45f) ? 4 : 3;
      if (baseLvl > b.buf[7][x]) b.buf[7][x] = baseLvl;
      if (amp > 0.38f) {
        uint8_t crestLvl = (amp > 0.85f) ? 2 : 1;
        if (crestLvl > b.buf[6][x]) b.buf[6][x] = crestLvl;
      }
    } else if (amp < -0.22f) {
      b.buf[7][x] = 1; // gentle trough dip
    }
  }

  // 3) Brief impact crater dips on bottom line
  for (int i = 0; i < BUCKET_MAX_CRATERS; i++) {
    const ImpactCrater &cr = b.craters[i];
    if (!cr.active) continue;
    b.buf[7][cr.x] = 1;
    if (cr.width > 0) {
      if (cr.x > 0 && b.buf[7][cr.x - 1] > 1) b.buf[7][cr.x - 1] = 1;
      if (cr.x < BUCKET_WATER_COLS - 1 && b.buf[7][cr.x + 1] > 1) b.buf[7][cr.x + 1] = 1;
    }
  }

  // 4) Central Worthington jet stem rising straight up from the ripple center
  for (int i = 0; i < BUCKET_MAX_JETS; i++) {
    const WaterJet &j = b.jets[i];
    if (!j.active) continue;
    float t = j.elapsed;
    int x = j.x;
    bool tall = (j.mass >= 2);

    if (t < JET_CRATER_END) {
      // Energy gathers under surface
      b.buf[7][x] = 1;
    } else if (t < JET_RISE_END) {
      // Stem pushes up into row 6
      float f = (t - JET_CRATER_END) / (JET_RISE_END - JET_CRATER_END);
      b.buf[7][x] = 4;
      uint8_t stemLvl = (f > 0.5f) ? 4 : 3;
      if (stemLvl > b.buf[6][x]) b.buf[6][x] = stemLvl;
    } else if (t < JET_PINCH_TIME) {
      // Compact stem neck matched to the 2-dot rebound height
      b.buf[7][x] = 3;
      if (tall) {
        if (2 > b.buf[6][x]) b.buf[6][x] = 2; // thin neck
        if (4 > b.buf[5][x]) b.buf[5][x] = 4; // bright tip about to pinch off
      } else {
        if (4 > b.buf[6][x]) b.buf[6][x] = 4; // compact bright stem before pinching off to row 5
      }
    } else {
      // Stem retracts smoothly back down while the small rebound drop rises above it
      float f = (t - JET_PINCH_TIME) / (JET_END_TIME - JET_PINCH_TIME); // 0..1
      if (f < 0.50f) {
        b.buf[7][x] = 3;
        uint8_t lvl6 = (f < 0.25f) ? 3 : 2;
        if (lvl6 > b.buf[6][x]) b.buf[6][x] = lvl6;
      } else if (f < 0.85f) {
        b.buf[7][x] = 3;
        if (1 > b.buf[6][x]) b.buf[6][x] = 1;
      } else {
        if (3 > b.buf[7][x]) b.buf[7][x] = 3;
      }
    }
  }

  // 5) Small crisp rebound droplet going straight upward (no heavy trail — delicate!)
  for (int i = 0; i < BUCKET_MAX_REBOUNDS; i++) {
    const ReboundDrop &rd = b.rebounds[i];
    if (!rd.active) continue;
    int ry = (int)roundf(rd.y);
    if (ry >= 0 && ry < BUCKET_SIZE) {
      // Bright right after pinch-off, gently airy (Stage 3) near the apex
      uint8_t dropLvl = (fabsf(rd.vy) < 3.0f) ? 3 : 4;
      if (dropLvl > b.buf[ry][rd.x]) b.buf[ry][rd.x] = dropLvl;
    }
  }

  // 6) Incoming falling drops from the top + velocity-scaled motion trail
  for (int i = 0; i < BUCKET_MAX_DROPS; i++) {
    const WaterDrop &d = b.drops[i];
    if (!d.active) continue;
    if (d.building) {
      unsigned long elapsed = nowMs - d.buildStartMs;
      uint8_t stage = (elapsed < 70UL) ? 1 : ((elapsed < 140UL) ? 2 : ((elapsed < 210UL) ? 3 : 4));
      if (stage > b.buf[0][d.x]) b.buf[0][d.x] = stage;
    } else {
      int dy = (int)roundf(d.y);
      if (dy >= 0 && dy < BUCKET_SIZE) {
        b.buf[dy][d.x] = BUCKET_PWM_STAGES;
      }
      if (d.mass >= 2) {
        // Merged Super-Drop: heavier elongated 2-pixel bright core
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

  // 7) Micro-spray / collision fragments
  for (int i = 0; i < BUCKET_MAX_SPLASH; i++) {
    const SplashDrop &p = b.splash[i];
    if (!p.active) continue;
    int px = bucketClampInt((int)roundf(p.x), 0, BUCKET_WATER_COLS - 1);
    int py = (int)roundf(p.y);
    if (py >= 0 && py < BUCKET_SIZE) {
      float ratio = (p.maxLife > 0.0f) ? (p.life / p.maxLife) : 0.0f;
      uint8_t lvl = (ratio > 0.55f) ? 3 : ((ratio > 0.25f) ? 2 : 1);
      if (lvl > b.buf[py][px]) b.buf[py][px] = lvl;
    }
  }
}

inline int syncBucketWithSecond(WaterBucket &b, int currentSec, int forbiddenCol) {
  currentSec = bucketClampInt(currentSec, 0, 59);

  if (!b.initialized) {
    b.initialized = true;
    b.lastSecond = currentSec;
    return -1;
  }

  if (currentSec == b.lastSecond) {
    return -1;
  }

  b.lastSecond = currentSec;
  // Every exact second, spawn a brand-new independent drop (no filling, no waiting!)
  return spawnWaterDrop(b, forbiddenCol);
}

// Call frequently from clock render loop. Both panels drop every second
// from different random top columns onto the single glowing bottom water line.
inline void updateBuckets(int /*hour24*/, int /*minute*/, int second) {
  unsigned long nowMs = millis();
  float dt = (float)(nowMs - lastBucketUpdateMs) / 1000.0f;
  lastBucketUpdateMs = nowMs;
  if (dt < 0.0f) dt = 0.0f;
  if (dt > 0.08f) dt = 0.08f;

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
  uint8_t maxStage = bucketNightDimCap ? 3 : BUCKET_PWM_STAGES;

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
    leftCol = spawnWaterDrop(waterBuckets[BUCKET_LEFT], -1);
  }
  if (side == BUCKET_RIGHT || side == 2) {
    int avoid = (leftCol >= 0) ? leftCol : waterBuckets[BUCKET_LEFT].lastDropX;
    spawnWaterDrop(waterBuckets[BUCKET_RIGHT], avoid);
  }
}

// Demo a guaranteed mid-air Super-Drop merge + tall Worthington jet & high rebound drop!
inline void triggerBucketTestCollision(int side) {
  int leftCol = -1;
  if (side == BUCKET_LEFT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_LEFT];
    int col = pickBucketDropCol(b, -1);
    leftCol = col;
    spawnWaterDrop(b, -1, true, col, 1.4f, 0.4f, 1);
    spawnWaterDrop(b, -1, true, col, 0.0f, 5.2f, 1);
  }
  if (side == BUCKET_RIGHT || side == 2) {
    WaterBucket &b = waterBuckets[BUCKET_RIGHT];
    int col = pickBucketDropCol(b, leftCol);
    spawnWaterDrop(b, leftCol, true, col, 1.4f, 0.4f, 1);
    spawnWaterDrop(b, leftCol, true, col, 0.0f, 5.2f, 1);
  }
}

// Trigger a calm center ripple + Worthington jet (kept compatible with /buckets?action=drain)
inline void triggerBucketTestDrain(int side) {
  if (side == BUCKET_LEFT || side == 2) {
    addRippleImpulse(waterBuckets[BUCKET_LEFT], 3, 1.3f);
    spawnWaterJet(waterBuckets[BUCKET_LEFT], 3, 2);
  }
  if (side == BUCKET_RIGHT || side == 2) {
    addRippleImpulse(waterBuckets[BUCKET_RIGHT], 4, 1.3f);
    spawnWaterJet(waterBuckets[BUCKET_RIGHT], 4, 2);
  }
}

#endif // BUCKETS_H
