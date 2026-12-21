#ifndef GAME_STATE_H
#define GAME_STATE_H

#include <Arduino.h>

// =======================================================================
// Game Layout Configuration (8-panel 64x8 MAX7219 Display)
//   Panels 0..1 (cols 0..15):  16x8 Ball Balancing Game Arena (EXACTLY 2 panels)
//   Panels 2..7 (cols 16..63): Independent HH:MM:SS Digital Clock (6 panels)
// =======================================================================
#define GAME_PANEL_START    0
#define GAME_PANEL_COUNT    2
#define GAME_WIDTH          (GAME_PANEL_COUNT * 8) // 16 columns (x = 0..15)
#define GAME_HEIGHT         8                      // 8 rows     (y = 0..7)
#define GAME_CLOCK_START    2                      // Panel 2 (col 16..63, 48 cols)
#define GAME_CLOCK_END      7                      // Panel 7

// Clean finite state machine for the mini-game
enum GameState : uint8_t {
  CLOCK_MODE   = 0, // Normal 8-panel clock operation (game off)
  GAME_READY   = 1, // Game mode active on Panels 0..1, waiting / counting down
  GAME_PLAYING = 2, // Active ball-balancing physics & scoring
  GAME_OVER    = 3, // Ball missed paddle; showing score animation
  GAME_RESTART = 4  // Short non-blocking wipe animation before relaunch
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

// Tunable physics & gameplay parameters (adjustable at runtime via web UI)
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

  float speedScalePerHit = 0.025f;      // Gradual difficulty ramp per successful catch
  float maxSpeedScale    = 1.55f;       // Caps speed so gameplay remains fair
  float paddleMoveSpeed  = 15.0f;       // Smooth, controllable horizontal speed (cols / s)
  bool  autoPlayDefault  = true;        // ESP32 AI plays automatically by default

  unsigned long countdownMs   = 1000UL; // Quick 3-2-1 countdown on start
  unsigned long restartAnimMs = 400UL;  // Wipe transition before relaunch
  unsigned long autoRestartMs = 2000UL; // Score display pause before AI restarts
};

#endif // GAME_STATE_H
