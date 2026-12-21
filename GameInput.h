#ifndef GAME_INPUT_H
#define GAME_INPUT_H

#include <Arduino.h>

// =======================================================================
// GameInput: Hardware-Decoupled Input Layer
//   - Primary control: Website UI (buttons, hold, drag slider, keyboard)
//   - Ready for optional future physical buttons on free ESP32-C3 GPIOs
//     (GPIO 1 = Left, GPIO 3 = Right, GPIO 5 = Start/Restart).
//     All physical hooks are disabled by default so zero pins are changed.
// =======================================================================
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

  // Call each loop iteration to poll optional physical buttons & watchdog
  void update(unsigned long nowMs) {
    // Auto-release web hold if client disconnects / drops release packet
    if ((webLeftHeld || webRightHeld) && (nowMs - lastWebHoldMs > GAME_HOLD_WATCHDOG_MS)) {
      webLeftHeld = false;
      webRightHeld = false;
    }

#if GAME_HW_BUTTONS_ENABLED
    pollPhysicalButtons(nowMs);
#endif
  }

  // ---- Website / external input API ----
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
    if (webLeftHeld || webRightHeld) {
      lastWebHoldMs = nowMs;
    }
  }

  void queueStepLeft() {
    hasTarget = false;
    if (pendingStepDelta > -8) pendingStepDelta--;
  }

  void queueStepRight() {
    hasTarget = false;
    if (pendingStepDelta < 8) pendingStepDelta++;
  }

  void setTargetNormalized(float norm01) {
    if (norm01 < 0.0f) norm01 = 0.0f;
    if (norm01 > 1.0f) norm01 = 1.0f;
    targetNorm = norm01;
    hasTarget = true;
    webLeftHeld = false;
    webRightHeld = false;
  }

  // Debounced start / restart trigger
  void triggerStart(unsigned long nowMs) {
    if (nowMs - lastStartTriggerMs >= GAME_START_DEBOUNCE_MS) {
      startQueued = true;
      lastStartTriggerMs = nowMs;
    }
  }

  // ---- Consumers used by GameEngine ----
  bool isLeftHeld() const { return webLeftHeld || hwLeftHeld; }
  bool isRightHeld() const { return webRightHeld || hwRightHeld; }

  int consumeStepDelta() {
    int d = pendingStepDelta;
    pendingStepDelta = 0;
    return d;
  }

  bool hasActiveTarget() const { return hasTarget; }
  float getTargetNormalized() const { return targetNorm; }
  void clearTarget() { hasTarget = false; }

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
      if (stableStart == LOW) {
        triggerStart(nowMs);
      }
    }
  }
#endif
};

#endif // GAME_INPUT_H
