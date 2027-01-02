// ESP32-C3 SuperMini pinout for MAX7219:
// GPIO 6  - DataIn (DIN)
// GPIO 7  - LOAD / CS
// GPIO 4  - CLK

#include "Arduino.h"
#include <EEPROM.h>
#include <SPI.h>
#include <SPIFFS.h>
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <time.h>
#include <esp_sleep.h>
#include "driver/gpio.h"

// FPSTR macro for ESP32
#ifndef FPSTR
#define FPSTR(p) (reinterpret_cast<const __FlashStringHelper *>(p))
#endif

WebServer server(80);

bool show12HourClock = true;
bool show24HourClock = true;
bool showDate = true;
bool showWeather = true;
bool showHoliday = true;
bool showBuckets = true;
bool autoBrightness = true;
int manualBrightness = 1; // Default DAY_INTENSITY
bool showCustomText = false;
String customText = "";
bool displayPower = true;
bool displayNightOff = false;   // True during 3 AM–7 AM auto-off window (when autoBrightness is ON)
int lastDisplayIntensity = -1;  // Tracks regular clock display intensity

// Deep Sleep State & Config
bool enableDeepSleep = true;
int deepSleepStart = 3; // 3 AM default
int deepSleepEnd = 7;   // 7 AM default

// Stopwatch State
bool showStopwatch = false;
bool stopwatchActive = false;
unsigned long stopwatchStartMillis = 0;
unsigned long stopwatchElapsedMillis = 0;
// Timekeeping State
int h = 0, m = 0, s = 0;
float utcOffset = 5.5; // Offset in hours (e.g., IST +5.5)
long localEpoc = 0;
unsigned long localMillisAtUpdate = 0;
bool timeSynced = false;

long getSecondOfDay() {
  if (timeSynced) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 10)) {
      return (long)timeinfo.tm_hour * 3600L + (long)timeinfo.tm_min * 60L + (long)timeinfo.tm_sec;
    }
  }
  unsigned long elapsedSec = (millis() - localMillisAtUpdate) / 1000UL;
  long totalSec = localEpoc + elapsedSec;
  return ((totalSec % 86400L) + 86400L) % 86400L;
}

int getHour24() {
  return (int)(getSecondOfDay() / 3600L);
}

String date = "--/--/----";
String temp = "";               // Current temperature
String tempMin = "";            // Minimum temperature
String tempMax = "";            // Maximum temperature
String weatherCondition = "";   // Weather condition (e.g., Clouds, Rain)
String weatherDescription = ""; // Detailed description (e.g., scattered clouds)
String windSpeed = "";          // Wind speed (e.g., 3.5 m/s)
String holidayToday = "";
String holidayDescription = "";
String aqiDisplay = "";
String lat = "22.5726"; // Kolkata
String lon = "88.3639"; // Kolkata
int updCnt = 0; // Move updCnt here so it's globally accessible

bool hasWeatherData() {
  return (temp.length() > 0 && temp.indexOf("--") == -1 && weatherDescription.length() > 0 && weatherDescription != "Unknown");
}

bool hasAQIData() {
  return (aqiDisplay.length() > 0 && aqiDisplay.indexOf("--") == -1);
}

bool hasDateData() {
  return (timeSynced && date.length() > 0 && date != "--/--/----");
}

// EEPROM Addresses
#define ADDR_MIN_TEMP 0
#define ADDR_MAX_TEMP 4
#define ADDR_LAST_DAY 8
#define EEPROM_MAGIC 12345 // To check if EEPROM has been initialized
#define ADDR_MAGIC 12
#define EEPROM_MAGIC_V2 54321
#define EEPROM_MAGIC_V3 54323
#define EEPROM_MAGIC_V4 54324
#define EEPROM_MAGIC_V5 54325
#define EEPROM_MAGIC_V6 54326
#define ADDR_DISPLAY_POWER 16
#define ADDR_SHOW_12H 17
#define ADDR_SHOW_24H 18
#define ADDR_SHOW_DATE 19
#define ADDR_SHOW_WEATHER 20
#define ADDR_SHOW_HOLIDAY 21
#define ADDR_AUTO_BRIGHT 22
#define ADDR_MANUAL_BRIGHT 24
#define ADDR_SHOW_CUSTOM 28
#define ADDR_CUSTOM_TEXT 30
#define ADDR_DEEP_SLEEP_EN 95
#define ADDR_DEEP_SLEEP_ST 96
#define ADDR_DEEP_SLEEP_END 100
#define ADDR_SHOW_BUCKETS 116
#define ADDR_GAME_HIGHSCORE 120

void writeEEPROMString(int addr, const String &str, int maxLen) {
  int len = str.length();
  if (len > maxLen) len = maxLen;
  EEPROM.write(addr, (uint8_t)len);
  for (int i = 0; i < len; i++) {
    EEPROM.write(addr + 1 + i, (uint8_t)str[i]);
  }
}

String readEEPROMString(int addr, int maxLen) {
  uint8_t len = EEPROM.read(addr);
  if (len == 0xFF || len > maxLen) return "";
  char buf[maxLen + 1];
  for (int i = 0; i < len; i++) {
    buf[i] = (char)EEPROM.read(addr + 1 + i);
  }
  buf[len] = '\0';
  return String(buf);
}


int currentYear = 2026;
int currentMonth = 1;
int currentDay = 1;
float maxTemp = -100.0; // Set an extremely low initial value
float minTemp = 100.0;
float tempFloat1 = 0.0;
#define NUM_MAX 8

// Pin mapping for ESP32-C3 SuperMini
#define DIN_PIN 6 // Connect to MAX7219 DIN
#define CS_PIN 7  // Connect to MAX7219 CS/LOAD
#define CLK_PIN 4 // Connect to MAX7219 CLK

#include "fonts.h"
#include "max7219.h"
#include "buckets.h"
#include "game.h"

GameEngine ballGame;
bool gameModeEnabled = false;
bool gameClockForceRedraw = false;

#define DAY_INTENSITY 1
#define NIGHT_INTENSITY 0
#define NIGHT_START 18 // 6 PM
#define NIGHT_END 9    // 9 AM

// Deep Night Mode (Display completely OFF when deep sleep is disabled)
#define DEEP_NIGHT_START 3 // 3 AM
#define DEEP_NIGHT_END 7   // 7 AM

// =======================================================================
// CHANGE YOUR CONFIG HERE:
// =======================================================================
const char *ssid = "aniket_4g";       // SSID of local network
const char *password = "kolkata2003"; // Password on network

// Direct ESP32 -> Render/MongoDB telemetry PUT (event-driven: on any win-rate change, 30s min cooldown)
// Paste your deployed Render endpoint here, e.g.:
//   "https://your-service.onrender.com/api/game-snapshots"
// Leave empty "" to disable direct uploads from the ESP32.
const char *telemetryEndpoint = "https://ntp-clock-2-0.onrender.com/api/game-snapshots";
const unsigned long TELEMETRY_MIN_INTERVAL_MS = 30UL * 1000UL;       // 30s minimum gap between uploads
const unsigned long TELEMETRY_RETRY_MS        = 60UL * 1000UL;       // Retry in 60s after failure (lets Render finish waking)
const unsigned long TELEMETRY_SLOW_RETRY_MS   = 5UL * 60UL * 1000UL; // Back off to 5m after repeated failures
const unsigned long TELEMETRY_BOOT_DELAY_MS   = 15UL * 1000UL;       // Let NTP/game settle after boot
const uint8_t TELEMETRY_MAX_FAST_RETRIES      = 5;
unsigned long lastTelemetryAttemptMs = 0;
unsigned long telemetryWaitMs = 0;
unsigned long lastTelemetryOkMs = 0;
bool telemetryBooted = false;
bool telemetryHasSentInitial = false;
int lastSentWinRate = -1;
int lastSentWr1B = -1;
int lastSentWr2B = -1;
int lastSentWr3B = -1;
uint8_t telemetryFailCount = 0;
int lastTelemetryHttpCode = 0;
String lastTelemetryStatus = "pending";

// =======================================================================

void setGameModeActive(bool enable, bool persist = true); // forward declaration
void showGameClockPanels(); // forward declaration

void smartDelay(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    server.handleClient();
    yield();
  }
}


void enterDeepSleep(unsigned long sleepSeconds); // forward declaration
void checkNightDeepSleep(); // forward declaration
void updateBrightness(); // forward declaration
void getTime(); // forward declaration
void getTemperature(); // forward declaration
void getAQI(); // forward declaration
void getHoliday(); // forward declaration

void handleRoot() {
  unsigned long uptimeMillis = millis();
  unsigned long days = uptimeMillis / 86400000;
  unsigned long hours = (uptimeMillis / 3600000) % 24;
  unsigned long mins = (uptimeMillis / 60000) % 60;
  unsigned long secs = (uptimeMillis / 1000) % 60;
  String uptimeStr = String(days) + "d " + String(hours) + "h " + String(mins) + "m " + String(secs) + "s";
  String json = "{\"ok\":true,\"device\":\"ESP32-C3 NTP Clock\",\"ip\":\"" + WiFi.localIP().toString() + "\",\"uptime\":\"" + uptimeStr + "\"}";
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleUpdate() {
  if (server.hasArg("save_display")) {
    displayPower = server.hasArg("power");
    show12HourClock = server.hasArg("12h");
    show24HourClock = server.hasArg("24h");
    showDate = server.hasArg("date");
    showWeather = server.hasArg("weather");
    showHoliday = server.hasArg("holiday");
    showBuckets = server.hasArg("buckets");
    if (showBuckets && gameModeEnabled) {
      setGameModeActive(false);
    }
    
    EEPROM.put(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.put(ADDR_SHOW_12H, show12HourClock);
    EEPROM.put(ADDR_SHOW_24H, show24HourClock);
    EEPROM.put(ADDR_SHOW_DATE, showDate);
    EEPROM.put(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.put(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();

    // Check if enabled features have previous data; if not, fetch immediately
    if (showWeather) {
      if (!hasWeatherData() || !hasAQIData()) {
        Serial.println("Weather enabled without previous data -> Fetching weather & AQI now...");
        if (WiFi.status() == WL_CONNECTED) {
          getTemperature();
          getAQI();
        }
      }
      updCnt = 10;
    }

    if (showHoliday) {
      if (!hasDateData() || currentDay == 0) {
        if (WiFi.status() == WL_CONNECTED) {
          getTime();
        }
      }
      getHoliday();
      if (updCnt > 10) updCnt = 10;
    }

    if (showDate && !hasDateData()) {
      Serial.println("Date enabled without previous time sync -> Fetching time/date now...");
      if (WiFi.status() == WL_CONNECTED) {
        getTime();
      }
    }

    if ((show12HourClock || show24HourClock) && !timeSynced) {
      Serial.println("Clock enabled without previous time sync -> Fetching time now...");
      if (WiFi.status() == WL_CONNECTED) {
        getTime();
      }
    }

    updateBrightness();
    checkNightDeepSleep();
  } 
  else if (server.hasArg("save_advanced")) {
    showCustomText = server.hasArg("show_custom");
    if (server.hasArg("custom_text")) {
      customText = server.arg("custom_text");
      if (customText.length() > 60) customText = customText.substring(0, 60);
    }
    autoBrightness = server.hasArg("auto_bright");
    if (server.hasArg("brightness")) {
      manualBrightness = server.arg("brightness").toInt();
      if (manualBrightness < 0) manualBrightness = 0;
      if (manualBrightness > 15) manualBrightness = 15;
    }
    enableDeepSleep = server.hasArg("deep_sleep");
    if (server.hasArg("ds_start")) {
      deepSleepStart = server.arg("ds_start").toInt();
      if (deepSleepStart < 0) deepSleepStart = 0;
      if (deepSleepStart > 23) deepSleepStart = 23;
    }
    if (server.hasArg("ds_end")) {
      deepSleepEnd = server.arg("ds_end").toInt();
      if (deepSleepEnd < 0) deepSleepEnd = 0;
      if (deepSleepEnd > 23) deepSleepEnd = 23;
    }

    // Persist ALL advanced settings to EEPROM so they survive reboots
    EEPROM.put(ADDR_SHOW_CUSTOM, showCustomText);
    writeEEPROMString(ADDR_CUSTOM_TEXT, customText, 60);
    EEPROM.put(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.put(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.commit();

    // Force immediate hardware intensity refresh
    lastDisplayIntensity = -1;
    updateBrightness();

    // If user just enabled custom text with text, scroll it right away in clock mode
    if (showCustomText && customText.length() > 0 && !gameModeEnabled && !showStopwatch && displayPower && !displayNightOff) {
      updCnt = 10;
    }

    checkNightDeepSleep();
  }

  if (server.hasArg("json")) {
    String escaped = customText;
    escaped.replace("\\", "\\\\");
    escaped.replace("\"", "\\\"");
    String json;
    json.reserve(320);
    json += "{\"power\":" + String(displayPower ? "true" : "false");
    json += ",\"show12h\":" + String(show12HourClock ? "true" : "false");
    json += ",\"show24h\":" + String(show24HourClock ? "true" : "false");
    json += ",\"showDate\":" + String(showDate ? "true" : "false");
    json += ",\"showWeather\":" + String(showWeather ? "true" : "false");
    json += ",\"showHoliday\":" + String(showHoliday ? "true" : "false");
    json += ",\"showBuckets\":" + String(showBuckets ? "true" : "false");
    json += ",\"showCustomText\":" + String(showCustomText ? "true" : "false");
    json += ",\"customText\":\"" + escaped + "\"";
    json += ",\"autoBrightness\":" + String(autoBrightness ? "true" : "false");
    json += ",\"manualBrightness\":" + String(manualBrightness);
    json += ",\"enableDeepSleep\":" + String(enableDeepSleep ? "true" : "false");
    json += ",\"deepSleepStart\":" + String(deepSleepStart);
    json += ",\"deepSleepEnd\":" + String(deepSleepEnd);
    json += "}";
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
    return;
  }

  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

void handleStopwatch() {
  if (server.hasArg("action")) {
    String action = server.arg("action");
    if (action == "start") {
      if (!stopwatchActive) {
        stopwatchActive = true;
        stopwatchStartMillis = millis() - stopwatchElapsedMillis;
      }
    } else if (action == "stop") {
      if (stopwatchActive) {
        stopwatchActive = false;
        stopwatchElapsedMillis = millis() - stopwatchStartMillis;
      }
    } else if (action == "reset") {
      stopwatchActive = false;
      stopwatchElapsedMillis = 0;
    } else if (action == "toggle_show") {
      if (server.hasArg("show")) {
        showStopwatch = (server.arg("show") == "1");
      }
    }
  }
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain", "OK");
}

void handleStopwatchStatus() {
  unsigned long elapsed = stopwatchActive ? (millis() - stopwatchStartMillis) : stopwatchElapsedMillis;
  
  String json = "{";
  json += "\"active\":" + String(stopwatchActive ? "true" : "false") + ",";
  json += "\"elapsed\":" + String(elapsed) + ",";
  json += "\"show\":" + String(showStopwatch ? "true" : "false");
  json += "}";
  
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", json);
}

void handleManualSleep() {
  unsigned long sleepSec = 3600; // Default 1 hour
  if (server.hasArg("seconds")) {
    sleepSec = server.arg("seconds").toInt();
  } else if (server.hasArg("minutes")) {
    sleepSec = server.arg("minutes").toInt() * 60UL;
  } else if (server.hasArg("hours")) {
    sleepSec = server.arg("hours").toInt() * 3600UL;
  } else if (server.hasArg("until_morning")) {
    long currSec = getSecondOfDay();
    long endSec = (long)deepSleepEnd * 3600L;
    long diff = endSec - currSec;
    if (diff <= 0) diff += 86400L;
    sleepSec = diff;
  }

  if (sleepSec < 10) sleepSec = 10;

  String msg = "ESP32 entering Deep Sleep for " + String(sleepSec) + "s (~" + String(sleepSec / 60) + " mins). Wakeup timer set.";
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "text/plain", msg);
  delay(500);
  enterDeepSleep(sleepSec);
}

void handleBuckets() {
  if (server.hasArg("show")) {
    showBuckets = (server.arg("show") == "1" || server.arg("show") == "true");
    if (showBuckets && gameModeEnabled) {
      setGameModeActive(false);
    }
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    updateBrightness();
  }

  int side = 2; // both
  if (server.hasArg("side")) {
    String s = server.arg("side");
    if (s == "left" || s == "hour" || s == "24h") side = BUCKET_LEFT;
    else if (s == "right" || s == "min" || s == "60m") side = BUCKET_RIGHT;
  }

  String action = server.hasArg("action") ? server.arg("action") : "";
  if (action == "drop") {
    triggerBucketTestDrop(side);
  } else if (action == "collide") {
    triggerBucketTestCollision(side);
  } else if (action == "drain") {
    triggerBucketTestDrain(side);
  }

  String json = "{";
  json += "\"enabled\":" + String(showBuckets ? "true" : "false") + ",";
  json += "\"leftCol\":" + String(waterBuckets[BUCKET_LEFT].lastDropX) + ",";
  json += "\"rightCol\":" + String(waterBuckets[BUCKET_RIGHT].lastDropX);
  json += "}";

  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", json);
}

void setGameModeActive(bool enable, bool persist) {
  extern byte del;
  if (enable) {
    gameModeEnabled = true;
    // Automatically turn off side water drops when Game Mode is enabled
    if (showBuckets) {
      showBuckets = false;
      EEPROM.write(ADDR_SHOW_BUCKETS, 0);
      EEPROM.commit();
    }
    lastDisplayIntensity = -1; // Remove bucket night-dimming cap immediately
    setBucketNightDimCap(false);
    ballGame.setGameMode(true, scr);
    gameClockForceRedraw = true;
  } else {
    gameModeEnabled = false;
    ballGame.setGameMode(false, scr);
    del = 0;
    lastDisplayIntensity = -1;
    clr();
    refreshAll();
  }
  if (persist) {
    ballGame.saveToFlash(gameModeEnabled);
  }
}

void handleGame() {
  if (server.hasArg("reset_ai")) {
    ballGame.resetAIBrain();
    if (!gameModeEnabled) {
      setGameModeActive(true, false); // Start live immediately from Level 1
    }
  }

  if (server.hasArg("train")) {
    int eps = server.arg("train").toInt();
    ballGame.trainHeadlessEpisodes(eps);
  }

  if (server.hasArg("toggle")) {
    setGameModeActive(!gameModeEnabled);
  } else if (server.hasArg("mode")) {
    bool en = (server.arg("mode") == "1" || server.arg("mode") == "true");
    setGameModeActive(en);
  }

  if (server.hasArg("action")) {
    String action = server.arg("action");
    if (action == "start" || action == "restart") {
      if (!gameModeEnabled) {
        setGameModeActive(true);
      }
      ballGame.startOrRestart();
    } else if (action == "stop") {
      setGameModeActive(false);
    }
  }

  if (ballGame.consumeHighScoreDirty()) {
    uint16_t hs = (uint16_t)ballGame.getHighScore();
    EEPROM.put(ADDR_GAME_HIGHSCORE, hs);
    EEPROM.commit();
  }

  if (ballGame.consumeSaveRequest(millis())) {
    ballGame.saveToFlash(gameModeEnabled);
  }

  String gj = ballGame.getStatusJson(showBuckets);
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", gj);
}

void handleGameStatus() {
  String gj = ballGame.getStatusJson(showBuckets);
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", gj);
}

void handleGameConfig() {
  if (server.hasArg("reset")) {
    ballGame.resetTuningDefaults();
  } else {
    float g = server.hasArg("gravity") ? server.arg("gravity").toFloat() : ballGame.config.gravity;
    float s = server.hasArg("baseSpeed") ? server.arg("baseSpeed").toFloat() : ballGame.config.initVelX;
    float p = server.hasArg("paddleSpeed") ? server.arg("paddleSpeed").toFloat() : -1.0f;
    ballGame.applyTuning(g, s, p);
  }
  String gj = ballGame.getStatusJson(showBuckets);
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", gj);
}

void handleSettings() {
  String escaped = customText;
  escaped.replace("\\", "\\\\");
  escaped.replace("\"", "\\\"");
  String json;
  json.reserve(320);
  json += "{\"power\":" + String(displayPower ? "true" : "false");
  json += ",\"show12h\":" + String(show12HourClock ? "true" : "false");
  json += ",\"show24h\":" + String(show24HourClock ? "true" : "false");
  json += ",\"showDate\":" + String(showDate ? "true" : "false");
  json += ",\"showWeather\":" + String(showWeather ? "true" : "false");
  json += ",\"showHoliday\":" + String(showHoliday ? "true" : "false");
  json += ",\"showBuckets\":" + String(showBuckets ? "true" : "false");
  json += ",\"showCustomText\":" + String(showCustomText ? "true" : "false");
  json += ",\"customText\":\"" + escaped + "\"";
  json += ",\"autoBrightness\":" + String(autoBrightness ? "true" : "false");
  json += ",\"manualBrightness\":" + String(manualBrightness);
  json += ",\"enableDeepSleep\":" + String(enableDeepSleep ? "true" : "false");
  json += ",\"deepSleepStart\":" + String(deepSleepStart);
  json += ",\"deepSleepEnd\":" + String(deepSleepEnd);
  json += "}";
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

// =======================================================================
// Dynamic Holidays & Permanent Friends' Birthdays (SPIFFS CSV storage)
//   /holidays.csv  -> auto-synced public holidays (safe to overwrite)
//   /birthdays.csv -> permanent friends' birthdays (never overwritten by sync)
// Format per line: DAY,MONTH,NAME (optional #YEAR=2026 header in holidays.csv)
// =======================================================================
#define HOLIDAYS_FILE  "/holidays.csv"
#define BIRTHDAYS_FILE "/birthdays.csv"

static int syncedHolidayYear = 0;

bool ensureSpiffsReady() {
  static bool mounted = false;
  if (mounted) return true;
  // Never pass formatOnFail=true here: formatting flash inside an HTTP request blocks for seconds
  // and stalls the clock. SPIFFS is already mounted (with formatOnFail=true) in setup().
  if (!SPIFFS.begin(false)) {
    Serial.println("[CAL] SPIFFS mount failed!");
    return false;
  }
  mounted = true;
  return true;
}

void seedDefaultBirthdaysIfMissing() {
  if (!ensureSpiffsReady()) return;
  if (SPIFFS.exists(BIRTHDAYS_FILE)) return;
  File f = SPIFFS.open(BIRTHDAYS_FILE, "w");
  if (!f) return;
  // Permanent friends' birthdays kept intact across dynamic holiday updates
  f.print("17,2,Santanu\n");
  f.print("19,3,Ajay\n");
  f.print("30,9,Ayan\n");
  f.print("16,12,Aniket\n");
  f.close();
  Serial.println("[CAL] Seeded /birthdays.csv with friends' birthdays.");
}

String jsonEscapeStr(const String &in) {
  String out;
  out.reserve(in.length() + 4);
  for (size_t i = 0; i < in.length(); i++) {
    char c = in[i];
    if (c == '\\') out += "\\\\";
    else if (c == '"') out += "\\\"";
    else if (c == '\r' || c == '\n') continue;
    else out += c;
  }
  return out;
}

bool parseCsvEventLine(const String &rawLine, int &day, int &month, String &name) {
  String line = rawLine;
  line.trim();
  if (line.length() == 0 || line.startsWith("#")) return false;
  int c1 = line.indexOf(',');
  if (c1 <= 0) return false;
  int c2 = line.indexOf(',', c1 + 1);
  if (c2 <= c1 + 1) return false;
  day = line.substring(0, c1).toInt();
  month = line.substring(c1 + 1, c2).toInt();
  name = line.substring(c2 + 1);
  name.trim();
  if (day < 1 || day > 31 || month < 1 || month > 12 || name.length() == 0) return false;
  return true;
}

// Appends a JSON array of CSV events directly into `out` (avoids double-allocating Strings on ESP32-C3).
// Returns true if the file existed and could be opened.
bool appendCsvFileJsonArray(const char *path, String &out, int *outYear) {
  out += "[";
  if (!ensureSpiffsReady() || !SPIFFS.exists(path)) {
    out += "]";
    return false;
  }
  File f = SPIFFS.open(path, "r");
  if (!f) {
    out += "]";
    return false;
  }
  f.setTimeout(50);
  bool first = true;
  int count = 0;
  const int MAX_EVENTS = 250;
  while (f.available() && count < MAX_EVENTS) {
    if ((count & 15) == 15) yield();
    if (ESP.getFreeHeap() < 20000) {
      Serial.println("[CAL] Low heap while reading CSV; truncating JSON response.");
      break;
    }
    String line = f.readStringUntil('\n');
    if (line.length() > 160) line = line.substring(0, 160);
    line.trim();
    if (outYear && line.startsWith("#YEAR=")) {
      *outYear = line.substring(6).toInt();
      continue;
    }
    int d = 0, m = 0;
    String n;
    if (!parseCsvEventLine(line, d, m, n)) continue;
    if (!first) out += ",";
    first = false;
    out += "{\"day\":";
    out += d;
    out += ",\"month\":";
    out += m;
    out += ",\"name\":\"";
    out += jsonEscapeStr(n);
    out += "\"}";
    count++;
  }
  f.close();
  out += "]";
  return true;
}

void handleCorsOptions() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  server.send(204);
}

void handleGetEvents() {
  if (!ensureSpiffsReady()) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Cache-Control", "no-store");
    server.send(503, "application/json", "{\"ok\":false,\"error\":\"SPIFFS unavailable\"}");
    return;
  }
  if (ESP.getFreeHeap() < 24000) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Cache-Control", "no-store");
    server.send(503, "application/json", "{\"ok\":false,\"error\":\"Low heap\"}");
    return;
  }

  seedDefaultBirthdaysIfMissing();
  int yr = 0;

  String json;
  json.reserve(1024);
  json += "{\"year\":0,\"hasSyncedHolidays\":false,\"holidays\":";
  bool hasSyncedHolidays = appendCsvFileJsonArray(HOLIDAYS_FILE, json, &yr);
  if (yr > 0) syncedHolidayYear = yr;
  json += ",\"birthdays\":";
  appendCsvFileJsonArray(BIRTHDAYS_FILE, json, nullptr);
  json += "}";

  if (yr > 0) {
    json.replace("\"year\":0", "\"year\":" + String(yr));
  }
  if (hasSyncedHolidays) {
    json.replace("\"hasSyncedHolidays\":false", "\"hasSyncedHolidays\":true");
  }

  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void handleSaveHolidays() {
  if (!ensureSpiffsReady()) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"SPIFFS mount failed\"}");
    return;
  }
  String body = server.arg("plain");
  File f = SPIFFS.open(HOLIDAYS_FILE, "w");
  if (!f) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"Write failed\"}");
    return;
  }
  f.print(body);
  f.close();
  getHoliday();
  handleGetEvents();
}

void handleSaveBirthdays() {
  if (!ensureSpiffsReady()) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"SPIFFS mount failed\"}");
    return;
  }
  String body = server.arg("plain");
  File f = SPIFFS.open(BIRTHDAYS_FILE, "w");
  if (!f) {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.send(500, "application/json", "{\"ok\":false,\"error\":\"Write failed\"}");
    return;
  }
  f.print(body);
  f.close();
  getHoliday();
  handleGetEvents();
}

void handleTelemetryStatus() {
  unsigned long nowMs = millis();
  long cooldownLeftSec = 0;
  if (telemetryBooted) {
    unsigned long elapsed = nowMs - lastTelemetryAttemptMs;
    cooldownLeftSec = (elapsed < telemetryWaitMs) ? (long)((telemetryWaitMs - elapsed) / 1000UL) : 0L;
  }
  long lastOkAgoSec = (lastTelemetryOkMs > 0) ? (long)((nowMs - lastTelemetryOkMs) / 1000UL) : -1L;

  int wrAll = 0, wr1 = 0, wr2 = 0, wr3 = 0;
  ballGame.getWinRates(wrAll, wr1, wr2, wr3);
  bool pendingChange = !telemetryHasSentInitial ||
                       (wrAll != lastSentWinRate) ||
                       (wr1 != lastSentWr1B) ||
                       (wr2 != lastSentWr2B) ||
                       (wr3 != lastSentWr3B);

  String json;
  json.reserve(320);
  json += "{\"endpoint\":\"" + jsonEscapeStr(String(telemetryEndpoint)) + "\"";
  json += ",\"mode\":\"winrate-change-30s\"";
  json += ",\"lastHttpCode\":" + String(lastTelemetryHttpCode);
  json += ",\"lastStatus\":\"" + jsonEscapeStr(lastTelemetryStatus) + "\"";
  json += ",\"failCount\":" + String(telemetryFailCount);
  json += ",\"cooldownLeftSec\":" + String(cooldownLeftSec);
  json += ",\"pendingChange\":" + String(pendingChange ? "true" : "false");
  json += ",\"lastSentWR\":[" + String(lastSentWinRate) + "," + String(lastSentWr1B) + "," + String(lastSentWr2B) + "," + String(lastSentWr3B) + "]";
  json += ",\"currWR\":[" + String(wrAll) + "," + String(wr1) + "," + String(wr2) + "," + String(wr3) + "]";
  json += ",\"lastOkAgoSec\":" + String(lastOkAgoSec);
  json += ",\"freeHeap\":" + String(ESP.getFreeHeap());
  json += ",\"maxBlock\":" + String(ESP.getMaxAllocHeap());
  json += "}";

  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", json);
}

void showStaticIP(String ip) {
  clr();
  int totalWidth = 0;
  for (int i = 0; i < ip.length(); i++) {
    char c = ip[i];
    if (c >= '0' && c <= '9') {
      int digitIndex = c - '0';
      int len = pgm_read_byte(dig3x8);
      int w = pgm_read_byte(dig3x8 + 1 + digitIndex * len);
      totalWidth += w + 1;
    } else if (c == '.') {
      totalWidth += 2;
    }
  }
  if (totalWidth > 0) totalWidth--;

  int col = (64 - totalWidth) / 2;
  if (col < 0) col = 0;

  for (int i = 0; i < ip.length(); i++) {
    char c = ip[i];
    if (c >= '0' && c <= '9') {
      int digitIndex = c - '0';
      showDigit(digitIndex, col, dig3x8);
      int len = pgm_read_byte(dig3x8);
      int w = pgm_read_byte(dig3x8 + 1 + digitIndex * len);
      col += w + 1;
    } else if (c == '.') {
      setCol(col, B01000000);
      col += 2;
    }
  }
  refreshAll();
}

void setup() {
  Serial.begin(115200);
  EEPROM.begin(512);

  esp_sleep_wakeup_cause_t wakeupReason = esp_sleep_get_wakeup_cause();
  bool wokeFromDeepSleep = (wakeupReason == ESP_SLEEP_WAKEUP_TIMER);

  // Release deep-sleep GPIO holds before initializing MAX7219
  gpio_deep_sleep_hold_dis();
  gpio_hold_dis((gpio_num_t)DIN_PIN);
  gpio_hold_dis((gpio_num_t)CS_PIN);
  gpio_hold_dis((gpio_num_t)CLK_PIN);

  initMAX7219();
  initBuckets();
  sendCmdAll(CMD_SHUTDOWN, 1);
  sendCmdAll(CMD_INTENSITY, 0);

  // Load persistent configuration and temperature data
  int magic;
  EEPROM.get(ADDR_MAGIC, magic);
  if (magic == EEPROM_MAGIC_V6) {
    EEPROM.get(ADDR_MIN_TEMP, minTemp);
    EEPROM.get(ADDR_MAX_TEMP, maxTemp);
    EEPROM.get(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.get(ADDR_SHOW_12H, show12HourClock);
    EEPROM.get(ADDR_SHOW_24H, show24HourClock);
    EEPROM.get(ADDR_SHOW_DATE, showDate);
    EEPROM.get(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.get(ADDR_SHOW_HOLIDAY, showHoliday);
    showBuckets = (EEPROM.read(ADDR_SHOW_BUCKETS) != 0);
    EEPROM.get(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.get(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.get(ADDR_SHOW_CUSTOM, showCustomText);
    customText = readEEPROMString(ADDR_CUSTOM_TEXT, 60);
    EEPROM.get(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.get(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.get(ADDR_DEEP_SLEEP_END, deepSleepEnd);

    // Validate float and integer bounds from EEPROM to prevent NaN/garbage
    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;
    if (deepSleepStart < 0 || deepSleepStart > 23) deepSleepStart = 3;
    if (deepSleepEnd < 0 || deepSleepEnd > 23) deepSleepEnd = 7;
    Serial.println("Restored configs from EEPROM (V6)");
  } else if (magic == EEPROM_MAGIC_V5) {
    EEPROM.get(ADDR_MIN_TEMP, minTemp);
    EEPROM.get(ADDR_MAX_TEMP, maxTemp);
    EEPROM.get(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.get(ADDR_SHOW_12H, show12HourClock);
    EEPROM.get(ADDR_SHOW_24H, show24HourClock);
    EEPROM.get(ADDR_SHOW_DATE, showDate);
    EEPROM.get(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.get(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.get(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.get(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.get(ADDR_SHOW_CUSTOM, showCustomText);
    customText = readEEPROMString(ADDR_CUSTOM_TEXT, 60);
    EEPROM.get(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.get(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.get(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    showBuckets = true;

    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;
    if (deepSleepStart < 0 || deepSleepStart > 23) deepSleepStart = 3;
    if (deepSleepEnd < 0 || deepSleepEnd > 23) deepSleepEnd = 7;

    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Upgraded configs from EEPROM (V5 -> V6)");
  } else if (magic == EEPROM_MAGIC_V4) {
    EEPROM.get(ADDR_MIN_TEMP, minTemp);
    EEPROM.get(ADDR_MAX_TEMP, maxTemp);
    EEPROM.get(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.get(ADDR_SHOW_12H, show12HourClock);
    EEPROM.get(ADDR_SHOW_24H, show24HourClock);
    EEPROM.get(ADDR_SHOW_DATE, showDate);
    EEPROM.get(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.get(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.get(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.get(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.get(ADDR_SHOW_CUSTOM, showCustomText);
    customText = readEEPROMString(ADDR_CUSTOM_TEXT, 60);
    EEPROM.get(ADDR_DEEP_SLEEP_END, deepSleepEnd);

    enableDeepSleep = true;
    deepSleepStart = 3;

    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;
    if (deepSleepEnd < 0 || deepSleepEnd > 23) deepSleepEnd = 7;

    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Upgraded configs from EEPROM (V4 -> V6)");
  } else if (magic == EEPROM_MAGIC_V3) {
    EEPROM.get(ADDR_MIN_TEMP, minTemp);
    EEPROM.get(ADDR_MAX_TEMP, maxTemp);
    EEPROM.get(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.get(ADDR_SHOW_12H, show12HourClock);
    EEPROM.get(ADDR_SHOW_24H, show24HourClock);
    EEPROM.get(ADDR_SHOW_DATE, showDate);
    EEPROM.get(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.get(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.get(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.get(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.get(ADDR_SHOW_CUSTOM, showCustomText);
    customText = readEEPROMString(ADDR_CUSTOM_TEXT, 60);

    // Enable 3 AM deep sleep and reset fields that overlapped at EEPROM 96-99
    enableDeepSleep = true;
    deepSleepStart = 3;
    deepSleepEnd = 7;

    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;

    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Upgraded configs from EEPROM (V3 -> V6)");
  } else if (magic == EEPROM_MAGIC_V2) {
    EEPROM.get(ADDR_MIN_TEMP, minTemp);
    EEPROM.get(ADDR_MAX_TEMP, maxTemp);
    EEPROM.get(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.get(ADDR_SHOW_12H, show12HourClock);
    EEPROM.get(ADDR_SHOW_24H, show24HourClock);
    EEPROM.get(ADDR_SHOW_DATE, showDate);
    EEPROM.get(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.get(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.get(ADDR_MANUAL_BRIGHT, manualBrightness);
    autoBrightness = true;

    // Validate bounds
    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;

    // Save as V6
    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.put(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.put(ADDR_SHOW_CUSTOM, showCustomText);
    writeEEPROMString(ADDR_CUSTOM_TEXT, customText, 60);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Upgraded configs from EEPROM (V2 -> V6)");
  } else {
    // First time initialization
    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.put(ADDR_MIN_TEMP, minTemp);
    EEPROM.put(ADDR_MAX_TEMP, maxTemp);
    EEPROM.put(ADDR_LAST_DAY, 0);
    EEPROM.put(ADDR_DISPLAY_POWER, displayPower);
    EEPROM.put(ADDR_SHOW_12H, show12HourClock);
    EEPROM.put(ADDR_SHOW_24H, show24HourClock);
    EEPROM.put(ADDR_SHOW_DATE, showDate);
    EEPROM.put(ADDR_SHOW_WEATHER, showWeather);
    EEPROM.put(ADDR_SHOW_HOLIDAY, showHoliday);
    EEPROM.put(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.put(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.put(ADDR_SHOW_CUSTOM, showCustomText);
    writeEEPROMString(ADDR_CUSTOM_TEXT, customText, 60);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Initialized EEPROM to V6 defaults");
  }

  uint16_t savedHighScore = 0;
  EEPROM.get(ADDR_GAME_HIGHSCORE, savedHighScore);
  if (savedHighScore == 0xFFFF || savedHighScore > 65000) savedHighScore = 0;
  ballGame.begin((int)savedHighScore);
  if (ballGame.loadFromFlash()) {
    Serial.print("Restored RL Brain from NVS: Lv.");
    Serial.print(ballGame.getLevel());
    Serial.print(" Balls=");
    Serial.print(ballGame.getActiveBalls());
    Serial.print(" Speed=");
    Serial.print(ballGame.getLevelSpeed(), 2);
    Serial.print("x Ep=");
    Serial.print(ballGame.rlAgent.episodes);
    Serial.print(" Knowledge=");
    Serial.print(ballGame.rlAgent.getKnowledgePercent());
    Serial.println("%");
  } else {
    Serial.println("No saved RL brain found; starting fresh");
  }

  Serial.print("Connecting WiFi ");
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.setSleep(false); // Prevent C3 SuperMini WiFi sleep stalls
  WiFi.begin(ssid, password);
  WiFi.setTxPower(WIFI_POWER_11dBm); // Balanced C3 SuperMini TX power (avoids 19.5dBm brownout)
  if (!wokeFromDeepSleep) {
    printStringWithShift("Connecting ", 16);
  }
  int wifiWaitDots = 0;
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
    wifiWaitDots++;
    if (wifiWaitDots % 20 == 0) {
      wl_status_t st = WiFi.status();
      Serial.print(" [status=");
      Serial.print((int)st);
      if (st == WL_NO_SSID_AVAIL) Serial.print(" NO_SSID");
      else if (st == WL_CONNECT_FAILED) Serial.print(" CONNECT_FAILED");
      Serial.println("]");
      if (wifiWaitDots >= 40) {
        wifiWaitDots = 0;
        WiFi.disconnect(true);
        delay(200);
        WiFi.begin(ssid, password);
        WiFi.setTxPower(WIFI_POWER_11dBm);
      }
    }
  }
  Serial.println("");
  Serial.print("Connected: ");
  Serial.println(WiFi.localIP());

  // Initialize native SNTP on ESP32
  configTime((long)(5.5 * 3600), 0, "pool.ntp.org", "time.google.com");

  server.on("/", handleRoot);
  server.on("/update", handleUpdate);
  server.on("/stopwatch", handleStopwatch);
  server.on("/stopwatch/status", handleStopwatchStatus);
  server.on("/sleep", handleManualSleep);
  server.on("/buckets", handleBuckets);
  server.on("/game", handleGame);
  server.on("/game/status", handleGameStatus);
  server.on("/game/config", handleGameConfig);
  server.on("/telemetry/status", handleTelemetryStatus);
  server.on("/settings", handleSettings);
  server.on("/events", HTTP_GET, handleGetEvents);
  server.on("/holidays", HTTP_POST, handleSaveHolidays);
  server.on("/holidays", HTTP_OPTIONS, handleCorsOptions);
  server.on("/birthdays", HTTP_POST, handleSaveBirthdays);
  server.on("/birthdays", HTTP_OPTIONS, handleCorsOptions);
  server.begin();
  Serial.println("HTTP server started");

  if (!wokeFromDeepSleep) {
    // Show static IP address on MAX7219 matrix on regular boot
    showStaticIP(WiFi.localIP().toString());
    smartDelay(6000);
    clr();
    refreshAll();
  }

  // Resume Game Mode automatically after power cut if it was ON
  if (ballGame.getSavedGameModeOn()) {
    setGameModeActive(true, false);
  }
}
// =======================================================================
#define MAX_DIGITS 16
byte dig[MAX_DIGITS] = {0};
byte digold[MAX_DIGITS] = {0};
byte digtrans[MAX_DIGITS] = {0};
int dots = 0;
long dotTime = 0;
long clkTime = 0;
int dx = 0;
int dy = 0;
byte del = 0;
// =======================================================================
void maybePostGameSnapshot() {
  if (telemetryEndpoint[0] == '\0') return;
  if (WiFi.status() != WL_CONNECTED) return;

  unsigned long nowMs = millis();
  if (!telemetryBooted) {
    telemetryBooted = true;
    lastTelemetryAttemptMs = nowMs;
    telemetryWaitMs = TELEMETRY_BOOT_DELAY_MS;
    return;
  }
  if ((nowMs - lastTelemetryAttemptMs) < telemetryWaitMs) {
    return;
  }

  // Event-driven trigger: upload initial baseline once, then only when any win rate changes
  int wrAll = 0, wr1 = 0, wr2 = 0, wr3 = 0;
  ballGame.getWinRates(wrAll, wr1, wr2, wr3);
  bool winRateChanged = !telemetryHasSentInitial ||
                        (wrAll != lastSentWinRate) ||
                        (wr1   != lastSentWr1B)    ||
                        (wr2   != lastSentWr2B)    ||
                        (wr3   != lastSentWr3B);
  if (!winRateChanged) {
    return;
  }

  String url = String(telemetryEndpoint);
  bool isHttps = url.startsWith("https://");

  // Guard ESP32-C3 heap before opening a TLS handshake
  uint32_t freeHeap = ESP.getFreeHeap();
  uint32_t maxBlock = ESP.getMaxAllocHeap();
  if (isHttps && (freeHeap < 45000 || maxBlock < 20000)) {
    telemetryFailCount++;
    lastTelemetryHttpCode = -100;
    lastTelemetryStatus = "low_heap (" + String(freeHeap) + "B, maxBlk " + String(maxBlock) + "B)";
    lastTelemetryAttemptMs = millis();
    telemetryWaitMs = (telemetryFailCount <= TELEMETRY_MAX_FAST_RETRIES)
                        ? TELEMETRY_RETRY_MS
                        : TELEMETRY_SLOW_RETRY_MS;
    Serial.printf("[TELEM] Skipped HTTPS PUT: %s; retrying in %lus\n",
                  lastTelemetryStatus.c_str(), telemetryWaitMs / 1000UL);
    return;
  }

  String gameJson = ballGame.getDynamicSnapshotJson();
  String body;
  body.reserve(gameJson.length() + 96);
  body += "{\"source\":\"esp32\",\"espUrl\":\"http://";
  body += WiFi.localIP().toString();
  body += "\",\"data\":";
  body += gameJson;
  body += "}";
  gameJson = ""; // Free temporary buffer before TLS handshake

  // Guard against invalid JSON tokens from non-finite floats (Arduino emits nan/inf)
  body.replace(":nan,", ":0,");
  body.replace(":nan}", ":0}");
  body.replace(":-nan,", ":0,");
  body.replace(":-nan}", ":0}");
  body.replace(":inf,", ":0,");
  body.replace(":inf}", ":0}");
  body.replace(":-inf,", ":0,");
  body.replace(":-inf}", ":0}");

  HTTPClient http;
  http.setReuse(false);
  // Keep blocking timeouts tight so waking/unreachable Render never freezes the desk clock
  // or LAN web server for 25-40s. The 60s retry timer handles Render cold-start wakeups.
  http.setConnectTimeout(4000); // 4s TCP connect timeout
  http.setTimeout(6000);        // 6s read timeout
  int httpCode = -1;
  bool began = false;

  if (isHttps) {
    WiFiClientSecure secureClient;
    secureClient.setInsecure(); // Render HTTPS endpoint
    secureClient.setHandshakeTimeout(6); // seconds
    began = http.begin(secureClient, url);
    if (began) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("Connection", "close");
      httpCode = http.PUT(body);
      http.end();
    }
    secureClient.stop();
  } else {
    WiFiClient plainClient;
    began = http.begin(plainClient, url);
    if (began) {
      http.addHeader("Content-Type", "application/json");
      http.addHeader("Connection", "close");
      httpCode = http.PUT(body);
      http.end();
    }
    plainClient.stop();
  }

  lastTelemetryHttpCode = httpCode;
  lastTelemetryAttemptMs = millis();

  if (began && httpCode >= 200 && httpCode < 300) {
    telemetryHasSentInitial = true;
    lastSentWinRate = wrAll;
    lastSentWr1B = wr1;
    lastSentWr2B = wr2;
    lastSentWr3B = wr3;
    telemetryFailCount = 0;
    lastTelemetryOkMs = lastTelemetryAttemptMs;
    telemetryWaitMs = TELEMETRY_MIN_INTERVAL_MS; // 30s minimum cooldown after HTTP 2xx
    lastTelemetryStatus = "ok";
    Serial.printf("[TELEM] PUT OK -> HTTP %d (%u B, WR=%d/%d/%d/%d%%), cooldown %lus\n",
                  httpCode, (unsigned)body.length(), wrAll, wr1, wr2, wr3,
                  TELEMETRY_MIN_INTERVAL_MS / 1000UL);
  } else {
    telemetryFailCount++;
    telemetryWaitMs = (telemetryFailCount <= TELEMETRY_MAX_FAST_RETRIES)
                        ? TELEMETRY_RETRY_MS
                        : TELEMETRY_SLOW_RETRY_MS;
    String errDetail = began ? http.errorToString(httpCode) : String("begin_failed");
    lastTelemetryStatus = errDetail;
    Serial.printf("[TELEM] PUT FAILED -> HTTP %d (%s, fail #%u, heap=%u/%u B), retrying in %lus\n",
                  httpCode, errDetail.c_str(), telemetryFailCount,
                  ESP.getFreeHeap(), ESP.getMaxAllocHeap(), telemetryWaitMs / 1000UL);
  }
}

void loop() {
  server.handleClient();

  // Non-blocking WiFi reconnect check
  static unsigned long lastWifiCheck = 0;
  if (millis() - lastWifiCheck > 10000) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi disconnected, reconnecting...");
      WiFi.reconnect();
    }
  }

  maybePostGameSnapshot();

  if (showStopwatch) {
    if (displayPower) {
      showStopwatchTime();
    } else {
      clr();
      refreshAll();
    }
    updateBrightness();
    smartDelay(50); // Refresh at ~20Hz to keep centiseconds looking fluid
    return;
  }

  if (gameModeEnabled) {
    if (millis() - dotTime > 500) {
      dotTime = millis();
      dots = !dots;
    }

    // Keep NTP time accurate in background without interrupting gameplay with scrolling text
    static unsigned long lastGameTimeSyncMs = 0;
    unsigned long syncInterval = timeSynced ? 600000UL : 30000UL;
    if (millis() - lastGameTimeSyncMs >= syncInterval) {
      lastGameTimeSyncMs = millis();
      getTime();
    }

    updateBrightness();
    checkNightDeepSleep(); // Trigger scheduled deep sleep even while Game Mode is active

    static bool wasDisplayOffInGame = false;
    if (displayPower && !displayNightOff) {
      if (wasDisplayOffInGame) {
        wasDisplayOffInGame = false;
        gameClockForceRedraw = true;
      }
      if (show12HourClock) {
        updateTime();
      } else if (show24HourClock) {
        updateTime1();
      }
      if (show12HourClock || show24HourClock) {
        showGameClockPanels();
      }
      ballGame.tick(scr);
      if (ballGame.consumeHighScoreDirty()) {
        uint16_t hs = (uint16_t)ballGame.getHighScore();
        EEPROM.put(ADDR_GAME_HIGHSCORE, hs);
        EEPROM.commit();
      }
      if (ballGame.consumeSaveRequest(millis())) {
        ballGame.saveToFlash(gameModeEnabled);
      }
    } else {
      wasDisplayOffInGame = true;
      clr();
      refreshAll();
      smartDelay(100);
    }
    yield();
    return;
  }

  // Auto-detect if active features have missing data and trigger fetch (with 30s throttle on failures)
  static unsigned long lastMissingDataRetry = 0;
  bool missingData = false;
  if (showWeather && (!hasWeatherData() || !hasAQIData())) {
    missingData = true;
  }
  if ((showDate || show12HourClock || show24HourClock) && !hasDateData()) {
    missingData = true;
  }
  if (missingData && (millis() - lastMissingDataRetry > 30000)) {
    lastMissingDataRetry = millis();
    updCnt = 0; // Force immediate data retrieval
  }

  if (updCnt <= 0) { 
    // If only clock (or clock+date) is selected, make the interval roughly 1 hour (90 cycles)
    // If weather/holiday is selected, keep it at 10 cycles (~10-15 mins)
    if (!showWeather && !showHoliday) {
      updCnt = 90; 
    } else {
      updCnt = 10;
    }
    
    Serial.println("Getting data...");
    if (showWeather || showHoliday) {
      printStringWithShift("   Getting data ", 15);
    }

    getTime(); // Always fetch time to stay in sync
    
    if (showWeather) {
      getTemperature();
      getAQI();
    }
    
    if (showHoliday) {
      getHoliday();
    }
    
    Serial.println("Data loaded");
    clkTime = millis();
  }

  // Show Date → Show Weather → Show Holiday → Show Custom Text Carousel
  unsigned long carouselDelay = (show12HourClock || show24HourClock) ? 40000 : 5000;
  if (millis() - clkTime > carouselDelay && !del && dots && displayPower && !showStopwatch) {
    clkTime = millis();

    if (showDate && !showStopwatch) {
      if (!hasDateData() && WiFi.status() == WL_CONNECTED) {
        getTime();
      }
      showCenteredText(date);
      smartDelay(4000);
    }

    if (showWeather && !showStopwatch) {
      if ((!hasWeatherData() || !hasAQIData()) && WiFi.status() == WL_CONNECTED) {
        getTemperature();
        getAQI();
      }
      printStringWithShift(temp.c_str(), 40);
      smartDelay(3000);
      printStringWithShift(("     Max: " + String(maxTemp, 1) + " \xB0" "C").c_str(), 40);
      smartDelay(2000);
      printStringWithShift(("     Min: " + String(minTemp, 1) + " \xB0" "C").c_str(), 40);
      smartDelay(2000);
      printStringWithShift(weatherDescription.c_str(), 40);
      smartDelay(3000);
      printStringWithShift(windSpeed.c_str(), 40);
      smartDelay(3000);
      printStringWithShift(aqiDisplay.c_str(), 40);
      smartDelay(3000);
    }

    if (showHoliday && holidayToday.length() > 0 && !showStopwatch) {
      printStringWithShift(holidayToday.c_str(), 40);
      smartDelay(3000);
      if (holidayDescription.length() > 0) {
        printStringWithShift(holidayDescription.c_str(), 40);
        smartDelay(3000);
      }
    }

    if (showCustomText && customText.length() > 0 && !showStopwatch) {
      printStringWithShift(("   " + customText).c_str(), 40);
      smartDelay(3000);
    }

    updCnt--;
    clkTime = millis();
  }

  if (millis() - dotTime > 500) { // Blink dots every 500ms
    dotTime = millis();
    dots = !dots;
  }

  updateBrightness(); // Adjust brightness based on time
  checkNightDeepSleep(); // Automatically enter ESP32 hardware deep sleep if scheduled

  if (displayPower) {
    if (show12HourClock || show24HourClock) {
      if (show12HourClock) {
        updateTime();       // Update the time in 12h format
      } else {
        updateTime1();      // Update the time in 24h format
      }
      showAnimClock();
    } else {
      del = 0;            // Release animation lock
      clr();              // Clear display if both clocks are disabled
      refreshAll();
      smartDelay(50);     // Prevent SPI hardware lockup from continuous high-speed loop
    }
  } else {
    clr();
    refreshAll();
    smartDelay(100);      // Throttle when display is powered down
  }
}

// =======================================================================

void showStopwatchTime() {
  // Correctly calculate elapsed time without doubling
  unsigned long elapsed = stopwatchActive ? (millis() - stopwatchStartMillis) : stopwatchElapsedMillis;

  unsigned long hours = (elapsed / 3600000) % 100;
  unsigned long minutes = (elapsed / 60000) % 60;
  unsigned long seconds = (elapsed / 1000) % 60;
  unsigned long centiseconds = (elapsed / 10) % 100;

  int d1 = hours / 10;
  int d2 = hours % 10;
  int d3 = minutes / 10;
  int d4 = minutes % 10;
  int d5 = seconds / 10;
  int d6 = seconds % 10;
  int d7 = centiseconds / 10;
  int d8 = centiseconds % 10;

  clr();
  
  // Draw all 8 digits using the 5x8 rounded font (dig5x8rn)
  showDigit(d1, 5, dig5x8rn);
  showDigit(d2, 11, dig5x8rn);
  showDigit(d3, 19, dig5x8rn);
  showDigit(d4, 25, dig5x8rn);
  showDigit(d5, 33, dig5x8rn);
  showDigit(d6, 39, dig5x8rn);
  showDigit(d7, 47, dig5x8rn);
  showDigit(d8, 53, dig5x8rn);

  // Separators
  setCol(17, B00100100); // Colon between Hours and Minutes
  setCol(31, B00100100); // Colon between Minutes and Seconds
  setCol(45, B01000000); // Decimal point between Seconds and Centiseconds

  refreshAll();
}

// =======================================================================

// Isolated animated clock renderer for Game Mode:
//   Panels 2..7 (cols 16..63, 48 px) display full-size HH:MM:SS in dig6x8
//   with the exact same non-blocking vertical digit-slide animation (30ms/step).
//   Panels 0..1 (cols 0..15) are NEVER modified here; refreshes ONLY Panels 2..7.
void showClockDigitClipped(char ch, int col, const uint8_t *data, int clockMinCol, int clockMaxCol, int shiftY) {
  if (shiftY < -8 || shiftY > 8) return;
  int len = pgm_read_byte(data);
  int w = pgm_read_byte(data + 1 + ch * len);
  for (int i = 0; i < w; i++) {
    int x = col + i;
    if (x >= clockMinCol && x <= clockMaxCol) {
      byte v = pgm_read_byte(data + 1 + ch * len + 1 + i);
      if (!shiftY)
        scr[x] = v;
      else
        scr[x] |= shiftY > 0 ? (v >> shiftY) : (v << -shiftY);
    }
  }
}

void showGameClockPanels() {
  static const byte digPos[6] = {16, 24, 33, 41, 50, 58}; // Exact 48 cols (16..63, Panels 2..7)
  const int digHt = 12;
  const int num = 6;
  const int clockMinCol = GAME_CLOCK_START * 8;         // 16 (Panel 2)
  const int clockMaxCol = (GAME_CLOCK_END + 1) * 8 - 1; // 63 (Panel 7)

  static unsigned long lastAnimFrameMs = 0;
  static int lastClockDots = -1;

  byte newDig[6];
  newDig[0] = h / 10;
  newDig[1] = h % 10;
  newDig[2] = m / 10;
  newDig[3] = m % 10;
  newDig[4] = s / 10;
  newDig[5] = s % 10;

  if (gameClockForceRedraw) {
    gameClockForceRedraw = false;
    del = 0;
    for (int i = 0; i < num; i++) {
      dig[i] = newDig[i];
      digold[i] = newDig[i];
      digtrans[i] = 0;
    }
    lastClockDots = dots;
    lastAnimFrameMs = millis();

    clrPanelRange(GAME_CLOCK_START, GAME_CLOCK_END);
    for (int i = 0; i < num; i++) {
      showClockDigitClipped(dig[i], digPos[i], dig6x8, clockMinCol, clockMaxCol, 0);
    }
    scr[31] = dots ? B00100100 : 0;
    scr[48] = dots ? B00100100 : 0;
    refreshPanelRange(GAME_CLOCK_START, GAME_CLOCK_END);
    return;
  }

  // Trigger vertical slide transition whenever any digit changes
  bool digitChanged = false;
  if (del == 0) {
    for (int i = 0; i < num; i++) {
      if (newDig[i] != dig[i]) {
        digitChanged = true;
        break;
      }
    }
    if (digitChanged) {
      del = digHt;
      for (int i = 0; i < num; i++) {
        digold[i] = dig[i];
        dig[i] = newDig[i];
        digtrans[i] = (dig[i] == digold[i]) ? 0 : digHt;
      }
    }
  }

  bool dotsChanged = (dots != lastClockDots);
  unsigned long nowMs = millis();

  if (del == 0) {
    // No slide active: only redraw when blinking colons toggle
    if (!dotsChanged) return;
    lastClockDots = dots;
    scr[31] = dots ? B00100100 : 0;
    scr[48] = dots ? B00100100 : 0;
    refreshPanelRange(GAME_CLOCK_START, GAME_CLOCK_END);
    return;
  }

  // Step slide animation at 30ms per frame (non-blocking; game keeps running at ~60 Hz)
  if (!digitChanged && (nowMs - lastAnimFrameMs < 30UL)) {
    return;
  }
  lastAnimFrameMs = nowMs;
  lastClockDots = dots;

  clrPanelRange(GAME_CLOCK_START, GAME_CLOCK_END);
  del--;
  if (del == 0) {
    // Final frame: draw every digit cleanly settled at shiftY = 0
    for (int i = 0; i < num; i++) {
      digtrans[i] = 0;
      showClockDigitClipped(dig[i], digPos[i], dig6x8, clockMinCol, clockMaxCol, 0);
    }
  } else {
    for (int i = 0; i < num; i++) {
      if (digtrans[i] == 0) {
        showClockDigitClipped(dig[i], digPos[i], dig6x8, clockMinCol, clockMaxCol, 0);
      } else {
        showClockDigitClipped(digold[i], digPos[i], dig6x8, clockMinCol, clockMaxCol, digHt - digtrans[i]);
        showClockDigitClipped(dig[i], digPos[i], dig6x8, clockMinCol, clockMaxCol, -digtrans[i]);
        digtrans[i]--;
      }
    }
  }

  scr[31] = dots ? B00100100 : 0;
  scr[48] = dots ? B00100100 : 0;
  refreshPanelRange(GAME_CLOCK_START, GAME_CLOCK_END);
}

// =======================================================================

void showSimpleClock() {
  dx = dy = 0;
  clr();
  showDigit(h / 10, 7, dig6x8);
  showDigit(h % 10, 15, dig6x8);
  showDigit(m / 10, 24, dig6x8);
  showDigit(m % 10, 32, dig6x8);
  // showDigit(s/10, 38, dig6x8);
  // showDigit(s%10, 46, dig6x8);
  setCol(22, dots ? B00100100 : 0);
  setCol(39, dots ? B00100100 : 0);
  refreshAll();
}

// =======================================================================

void showAnimClock() {
  byte digPos[6] = {8, 16, 25, 33, 42, 50}; // Full 6-panel clock (cols 8..55), 8px panels for buckets
  int digHt = 12;
  int num = 6;
  int i;
  
  if (del == 0) {
    byte newDig[6];
    newDig[0] = h / 10; // Always show leading zero for single-digit hours
    newDig[1] = h % 10;
    newDig[2] = m / 10;
    newDig[3] = m % 10;
    newDig[4] = s / 10;
    newDig[5] = s % 10;
    
    bool changed = false;
    for (i = 0; i < num; i++) {
      if (newDig[i] != dig[i]) {
        changed = true;
      }
    }
    
    if (changed) {
      del = digHt;
      for (i = 0; i < num; i++) {
        digold[i] = dig[i];
        dig[i] = newDig[i];
        digtrans[i] = (dig[i] == digold[i]) ? 0 : digHt;
      }
    }
  } else {
    del--;
  }

  clr();
  for (i = 0; i < num; i++) {
    if (digtrans[i] == 0) {
      dy = 0;
      showDigit(dig[i], digPos[i], dig6x8);
    } else {
      dy = digHt - digtrans[i];
      showDigit(digold[i], digPos[i], dig6x8);
      dy = -digtrans[i];
      showDigit(dig[i], digPos[i], dig6x8);
      digtrans[i]--;
    }
  }
  dy = 0;
  setCol(23, dots ? B00100100 : 0);
  setCol(40, dots ? B00100100 : 0);

  if (showBuckets) {
    int curHour24 = getHour24();
    updateBuckets(curHour24, m, s);
    applyBucketsToScreen(0, scr, NUM_MAX);
    refreshAll();

    // Non-blocking 30ms frame wait that pumps 4-stage software PWM at ~200 Hz
    // (1.25ms per phase x 4 phases = 5ms cycle; Stage 4 = 100% user brightness)
    unsigned long frameStartMs = millis();
    unsigned long lastPhysicsMs = frameStartMs;
    unsigned long nextPhaseUs = micros() + 1250UL;
    int pwmPhase = 1;

    while (millis() - frameStartMs < 30UL) {
      server.handleClient();

      unsigned long nowMs = millis();
      if (nowMs - lastPhysicsMs >= 15UL) {
        lastPhysicsMs = nowMs;
        updateBuckets(curHour24, m, s);
      }

      unsigned long nowUs = micros();
      if ((long)(nowUs - nextPhaseUs) >= 0) {
        applyBucketsToScreen(pwmPhase, scr, NUM_MAX);
        refreshBucketsOnly();
        pwmPhase = (pwmPhase + 1) & 3;
        nextPhaseUs = nowUs + 1250UL;
      }
      yield();
    }
  } else {
    refreshAll();
    smartDelay(30);
  }
}

// =======================================================================

void showDigit(char ch, int col, const uint8_t *data) {
  if (dy < -8 || dy > 8)
    return;
  int len = pgm_read_byte(data);
  int w = pgm_read_byte(data + 1 + ch * len);
  col += dx;
  for (int i = 0; i < w; i++)
    if (col + i >= 0 && col + i < 8 * NUM_MAX) {
      byte v = pgm_read_byte(data + 1 + ch * len + 1 + i);
      if (!dy)
        scr[col + i] = v;
      else
        scr[col + i] |= dy > 0 ? v >> dy : v << -dy;
    }
}

// =======================================================================

void setCol(int col, byte v) {
  if (dy < -8 || dy > 8)
    return;
  col += dx;
  if (col >= 0 && col < 8 * NUM_MAX)
    if (!dy)
      scr[col] = v;
    else
      scr[col] |= dy > 0 ? v >> dy : v << -dy;
}

// =======================================================================

int showChar(char ch, const uint8_t *data) {
  int len = pgm_read_byte(data);
  int i, w = pgm_read_byte(data + 1 + ch * len);
  for (i = 0; i < w; i++)
    scr[NUM_MAX * 8 + i] = pgm_read_byte(data + 1 + ch * len + 1 + i);
  scr[NUM_MAX * 8 + i] = 0;
  return w;
}

// =======================================================================

void printCharWithShift(unsigned char c, int shiftDelay) {
  // Support degree symbol (\xB0 = 176) mapping to font degree symbol (index '~' + 25 = 151)
  if (c == 176 || c == 0xB0) {
    c = '~' + 25;
  }
  if (c < ' ' || c > '~' + 25)
    return;
  c -= 32;
  int w = showChar(c, font);
  for (int i = 0; i < w + 1; i++) {
    if (showStopwatch) return; // Immediate responsiveness if stopwatch activated
    smartDelay(shiftDelay);
    scrollLeft();
    refreshAll();
  }
}

// =======================================================================

void printStringWithShift(const char *s, int shiftDelay) {
  while (*s) {
    if (showStopwatch) return;
    printCharWithShift((unsigned char)*s, shiftDelay);
    s++;
  }
}

void showCenteredText(String text) {
  clr();
  int totalWidth = 0;
  for (int i = 0; i < text.length(); i++) {
    unsigned char c = (unsigned char)text[i];
    if (c == 176 || c == 0xB0) c = '~' + 25;
    if (c < ' ' || c > '~' + 25) continue;
    c -= 32;
    int len = pgm_read_byte(font);
    totalWidth += pgm_read_byte(font + 1 + c * len) + 1;
  }
  if (totalWidth > 0) totalWidth--;
  
  int startCol = (NUM_MAX * 8 - totalWidth) / 2;
  if (startCol < 0) startCol = 0;
  
  int currentCol = startCol;
  for (int i = 0; i < text.length(); i++) {
    unsigned char c = (unsigned char)text[i];
    if (c == 176 || c == 0xB0) c = '~' + 25;
    if (c < ' ' || c > '~' + 25) continue;
    c -= 32;
    int len = pgm_read_byte(font);
    int w = pgm_read_byte(font + 1 + c * len);
    
    for (int j = 0; j < w; j++) {
      if (currentCol + j >= 0 && currentCol + j < 8 * NUM_MAX) {
        scr[currentCol + j] = pgm_read_byte(font + 1 + c * len + 1 + j);
      }
    }
    currentCol += w + 1;
  }
  refreshAll();
}

// =======================================================================

void checkDailyReset() {
  int lastDay = 0;
  EEPROM.get(ADDR_LAST_DAY, lastDay);
  if (lastDay != currentDay && currentDay > 0) {
    Serial.println("New day detected! Resetting daily min/max temps.");
    minTemp = (tempFloat1 != 0.0) ? tempFloat1 : 100.0;
    maxTemp = (tempFloat1 != 0.0) ? tempFloat1 : -100.0;
    EEPROM.put(ADDR_MIN_TEMP, minTemp);
    EEPROM.put(ADDR_MAX_TEMP, maxTemp);
    EEPROM.put(ADDR_LAST_DAY, currentDay);
    EEPROM.commit();
  }
}

void getTime() {
  struct tm timeinfo;
  // First attempt: ESP32 native SNTP
  if (getLocalTime(&timeinfo, 2000)) {
    h = timeinfo.tm_hour;
    m = timeinfo.tm_min;
    s = timeinfo.tm_sec;
    currentDay = timeinfo.tm_mday;
    currentMonth = timeinfo.tm_mon + 1;
    currentYear = timeinfo.tm_year + 1900;
    
    char dateBuf[16];
    snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%04d", currentDay, currentMonth, currentYear);
    date = String(dateBuf);
    
    localMillisAtUpdate = millis();
    localEpoc = (h * 3600L + m * 60L + s);
    timeSynced = true;
    Serial.println("Time synced via NTP: " + date + " " + String(h) + ":" + String(m) + ":" + String(s));
    checkDailyReset();
    return;
  }

  // Fallback: Query Google HTTP Date header if NTP port (UDP 123) is blocked
  Serial.println("NTP not ready, falling back to HTTP time...");
  WiFiClient client;
  if (!client.connect("www.google.com", 80)) {
    Serial.println("Connection to Google failed");
    return;
  }

  // Use HEAD request to retrieve headers only (avoids downloading the entire homepage body)
  const char *headReq = "HEAD / HTTP/1.1\r\nHost: www.google.com\r\nConnection: close\r\n\r\n";
  client.print(headReq);
  unsigned long timeout = millis();
  while (!client.available() && (millis() - timeout < 3000)) {
    delay(50);
  }

  while (client.connected() && client.available()) {
    String line = client.readStringUntil('\n');
    line.trim();
    if (line.length() == 0) break; // End of HTTP headers
    
    String upper = line;
    upper.toUpperCase();
    if (upper.startsWith("DATE: ")) {
      // Example: "Date: Sun, 01 Nov 2026 18:45:00 GMT"
      String rawDate = upper.substring(6);
      int comma = rawDate.indexOf(',');
      if (comma != -1) {
        String datePart = rawDate.substring(comma + 2);
        int d = datePart.substring(0, 2).toInt();
        String mon = datePart.substring(3, 6);
        int y = datePart.substring(7, 11).toInt();
        int utcH = datePart.substring(12, 14).toInt();
        int utcM = datePart.substring(15, 17).toInt();
        int utcS = datePart.substring(18, 20).toInt();

        int monNum = 1;
        if (mon == "JAN") monNum = 1;
        else if (mon == "FEB") monNum = 2;
        else if (mon == "MAR") monNum = 3;
        else if (mon == "APR") monNum = 4;
        else if (mon == "MAY") monNum = 5;
        else if (mon == "JUN") monNum = 6;
        else if (mon == "JUL") monNum = 7;
        else if (mon == "AUG") monNum = 8;
        else if (mon == "SEP") monNum = 9;
        else if (mon == "OCT") monNum = 10;
        else if (mon == "NOV") monNum = 11;
        else if (mon == "DEC") monNum = 12;

        struct tm utcTm = {0};
        utcTm.tm_year = y - 1900;
        utcTm.tm_mon = monNum - 1;
        utcTm.tm_mday = d;
        utcTm.tm_hour = utcH;
        utcTm.tm_min = utcM;
        utcTm.tm_sec = utcS;

        time_t utcEpoch = mktime(&utcTm);
        time_t localEpochSec = utcEpoch + (time_t)(utcOffset * 3600L);
        struct tm *loc = gmtime(&localEpochSec);
        if (loc) {
          h = loc->tm_hour;
          m = loc->tm_min;
          s = loc->tm_sec;
          currentDay = loc->tm_mday;
          currentMonth = loc->tm_mon + 1;
          currentYear = loc->tm_year + 1900;

          char dateBuf[16];
          snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%04d", currentDay, currentMonth, currentYear);
          date = String(dateBuf);

          localMillisAtUpdate = millis();
          localEpoc = (h * 3600L + m * 60L + s);
          timeSynced = true;
          Serial.println("Time synced via HTTP: " + date + " " + String(h) + ":" + String(m) + ":" + String(s));
          checkDailyReset();
        }
      }
      break; // Found Date header, close connection
    }
  }
  client.stop();
}

// =======================================================================

void updateTime() {
  if (timeSynced) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 10)) {
      h = timeinfo.tm_hour % 12;
      if (h == 0) h = 12;
      m = timeinfo.tm_min;
      s = timeinfo.tm_sec;
      if (currentDay != timeinfo.tm_mday) {
        currentDay = timeinfo.tm_mday;
        currentMonth = timeinfo.tm_mon + 1;
        currentYear = timeinfo.tm_year + 1900;
        char dateBuf[16];
        snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%04d", currentDay, currentMonth, currentYear);
        date = String(dateBuf);
        checkDailyReset();
      }
      return;
    }
  }

  // Millis fallback
  unsigned long elapsedSec = (millis() - localMillisAtUpdate) / 1000UL;
  long totalSec = localEpoc + elapsedSec;
  long secOfDay = ((totalSec % 86400L) + 86400L) % 86400L;
  int rawH = secOfDay / 3600;
  h = rawH % 12;
  if (h == 0) h = 12;
  m = (secOfDay % 3600) / 60;
  s = secOfDay % 60;
}

void updateTime1() {
  if (timeSynced) {
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 10)) {
      h = timeinfo.tm_hour; // 24-hour mode
      m = timeinfo.tm_min;
      s = timeinfo.tm_sec;
      if (currentDay != timeinfo.tm_mday) {
        currentDay = timeinfo.tm_mday;
        currentMonth = timeinfo.tm_mon + 1;
        currentYear = timeinfo.tm_year + 1900;
        char dateBuf[16];
        snprintf(dateBuf, sizeof(dateBuf), "%02d/%02d/%04d", currentDay, currentMonth, currentYear);
        date = String(dateBuf);
        checkDailyReset();
      }
      return;
    }
  }

  // Millis fallback
  unsigned long elapsedSec = (millis() - localMillisAtUpdate) / 1000UL;
  long totalSec = localEpoc + elapsedSec;
  long secOfDay = ((totalSec % 86400L) + 86400L) % 86400L;
  h = secOfDay / 3600; // 24-hour mode
  m = (secOfDay % 3600) / 60;
  s = secOfDay % 60;
}

String apiKey = "aadde4019b15170339824527dc726672"; // OpenWeatherMap API key
String city = "Kolkata";
String country = "IN";

void getTemperature() {
  WiFiClient client;
  const char *serverHost = "api.openweathermap.org";
  String request = "/data/2.5/weather?q=" + city + "," + country +
                   "&units=metric&appid=" + apiKey;

  Serial.println("Connecting to weather API...");

  if (!client.connect(serverHost, 80)) {
    Serial.println("Connection failed!");
    temp = " Temp: -- \xB0" "C";
    tempMin = "--";
    tempMax = "--";
    weatherCondition = "Unknown";
    weatherDescription = "Unknown";
    windSpeed = "--";
    return;
  }

  String httpReq = String("GET ") + request + " HTTP/1.1\r\nHost: " + serverHost +
                   "\r\nConnection: close\r\n\r\n";
  client.print(httpReq);

  unsigned long timeout = millis();
  while (!client.available() && (millis() - timeout < 3000)) {
    smartDelay(10);
  }

  String response;
  response.reserve(1024);
  while (client.available()) {
    response += client.readString();
  }
  client.stop();

  // Extract temperature
  int tempIndex = response.indexOf("\"temp\":");
  if (tempIndex != -1) {
    int tempEnd = response.indexOf(",", tempIndex);
    String tempValue = response.substring(tempIndex + 7, tempEnd);
    float tempFloat = tempValue.toFloat() + 0.03;
    temp = "    Temp: " + String(tempFloat, 1) + " \xB0" "C";
    bool changed = updateTemperature(tempFloat);
    if (changed) {
      EEPROM.commit();
      Serial.println("Temperature record updated in EEPROM");
    }
  } else {
    temp = " Temp: -- \xB0" "C";
  }

  // Extract min and max temperature
  int minIndex = response.indexOf("\"temp_min\":");
  if (minIndex != -1) {
    int minEnd = response.indexOf(",", minIndex);
    String minTempValue = response.substring(minIndex + 11, minEnd);
    float minTempFloat = minTempValue.toFloat();
    tempMin = "      Min: " + String(minTempFloat, 1) + " \xB0" "C";
  }

  int maxIndex = response.indexOf("\"temp_max\":");
  if (maxIndex != -1) {
    int maxEnd = response.indexOf(",", maxIndex);
    String maxTempValue = response.substring(maxIndex + 11, maxEnd);
    float maxTempFloat = maxTempValue.toFloat();
    tempMax = "       Max: " + String(maxTempFloat, 1) + " \xB0" "C";
  }

  // Extract weather condition (main)
  int weatherIndex = response.indexOf("\"main\":\"");
  if (weatherIndex != -1) {
    int weatherEnd = response.indexOf("\"", weatherIndex + 8);
    weatherCondition = "   Weather: " + response.substring(weatherIndex + 8, weatherEnd);
  } else {
    weatherCondition = "   Weather: Unknown";
  }

  // Extract weather description
  int descIndex = response.indexOf("\"description\":\"");
  if (descIndex != -1) {
    int descEnd = response.indexOf("\"", descIndex + 15);
    weatherDescription = "   Weather: " + response.substring(descIndex + 15, descEnd);
  } else {
    weatherDescription = "   Desc: Unknown";
  }

  // Extract wind speed
  int windIndex = response.indexOf("\"speed\":");
  if (windIndex != -1) {
    int windEnd = response.indexOf(",", windIndex);
    String windValue = response.substring(windIndex + 8, windEnd);
    float windKmph = windValue.toFloat() * 3.6; // Convert to km/h
    windSpeed = "    Wind speed: " + String(windKmph, 1) + " km/h";
  } else {
    windSpeed = "    Wind speed: -- km/h";
  }

  Serial.println(temp);
  Serial.println("Max: " + String(maxTemp, 1) + " \xB0" "C");
  Serial.println("Min: " + String(minTemp, 1) + " \xB0" "C");
  Serial.println(weatherCondition);
  Serial.println(weatherDescription);
  Serial.println(windSpeed);
}

bool updateTemperature(float newTemp) {
  tempFloat1 = newTemp; // Update current temperature
  bool changed = false;

  // Update maxTemp if the newTemp is higher
  if (tempFloat1 > maxTemp) {
    maxTemp = tempFloat1;
    EEPROM.put(ADDR_MAX_TEMP, maxTemp);
    changed = true;
  }

  // Update minTemp if the newTemp is lower
  if (tempFloat1 < minTemp) {
    minTemp = tempFloat1;
    EEPROM.put(ADDR_MIN_TEMP, minTemp);
    changed = true;
  }

  return changed;
}

void updateBrightness() {
  bool hasClockTime = (timeSynced || localEpoc != 0);
  if (autoBrightness && !hasClockTime)
    return; // Wait until time is synced only when Auto brightness schedule is ON

  int hour24 = hasClockTime ? getHour24() : 12;

  static bool lastPowerState = true; // true = ON, false = OFF
  static unsigned long lastRegRefreshMs = 0;

  int currentIntensity = DAY_INTENSITY;
  bool currentPowerState = displayPower;
  displayNightOff = false;

  if (autoBrightness && currentPowerState) {
    // Night Mode logic
    if (hour24 >= NIGHT_START || hour24 < NIGHT_END) {
      currentIntensity = NIGHT_INTENSITY;
    }

    // Deep Night Mode logic (turns OFF both clock and Game Mode during 3 AM–7 AM)
    int offStart = enableDeepSleep ? deepSleepStart : DEEP_NIGHT_START;
    int offEnd = enableDeepSleep ? deepSleepEnd : DEEP_NIGHT_END;
    bool inOffWindow = (offStart < offEnd)
                         ? (hour24 >= offStart && hour24 < offEnd)
                         : (offStart > offEnd && (hour24 >= offStart || hour24 < offEnd));
    if (inOffWindow) {
      currentPowerState = false;
      displayNightOff = true;
    }
  } else if (currentPowerState) {
    currentIntensity = manualBrightness;
  }

  // Handle Power State (Shutdown/Wakeup)
  if (currentPowerState != lastPowerState) {
    restoreMAX7219Registers(currentIntensity, currentPowerState);
    lastPowerState = currentPowerState;
    lastRegRefreshMs = millis();
    if (currentPowerState && gameModeEnabled) {
      gameClockForceRedraw = true;
    }
    Serial.print("Display Power updated to: ");
    Serial.println(currentPowerState ? "ON" : "OFF");
  }

  // Periodic MAX7219 self-heal every 30s (prevents blank digits after hours of SPI/noise glitches)
  bool needRegRefresh = (millis() - lastRegRefreshMs >= 30000UL);
  if (needRegRefresh) {
    lastRegRefreshMs = millis();
    restoreMAX7219Registers(currentIntensity, currentPowerState);
    if (currentPowerState && gameModeEnabled) {
      gameClockForceRedraw = true;
    }
  }

  // Handle Intensity (only if display is ON)
  static bool lastBucketDimApplied = false;
  bool applyBucketDim = showBuckets && !showStopwatch && !gameModeEnabled;
  if (currentPowerState && (needRegRefresh || (currentIntensity != lastDisplayIntensity) || (applyBucketDim != lastBucketDimApplied))) {
    sendCmdAll(CMD_INTENSITY, currentIntensity);
    if (applyBucketDim) {
      // Keep side water buckets gently dimmer than the middle clock panels
      int bucketIntensity = (currentIntensity > 0) ? ((currentIntensity * 3) / 4) : 0;
      sendCmd(0, CMD_INTENSITY, bucketIntensity);
      sendCmd(NUM_MAX - 1, CMD_INTENSITY, bucketIntensity);
      setBucketNightDimCap(currentIntensity == 0);
    } else {
      setBucketNightDimCap(false);
    }
    lastDisplayIntensity = currentIntensity;
    lastBucketDimApplied = applyBucketDim;
    if (!needRegRefresh) {
      Serial.print("Clock brightness updated to: ");
      Serial.println(currentIntensity);
    }
  }
}

void enterDeepSleep(unsigned long sleepSeconds) {
  if (sleepSeconds == 0) sleepSeconds = 3600; // Default 1 hour if 0

  // Persist latest high score & full RL state (including 1B/2B/3B win rates) before sleeping
  if (ballGame.consumeHighScoreDirty()) {
    uint16_t hs = (uint16_t)ballGame.getHighScore();
    EEPROM.put(ADDR_GAME_HIGHSCORE, hs);
    EEPROM.commit();
  }
  ballGame.saveToFlash(gameModeEnabled);

  Serial.print("Entering ESP32 Deep Sleep for ");
  Serial.print(sleepSeconds);
  Serial.println(" seconds...");

  // 1. Clear RAM, disable display test, put MAX7219 into shutdown, and lock pins
  clr();
  refreshAll();
  sendCmdAll(CMD_DISPLAYTEST, 0);
  sendCmdAll(CMD_SHUTDOWN, 0);
  deinitMAX7219SPI();
  digitalWrite(CS_PIN, HIGH);
  digitalWrite(CLK_PIN, LOW);
  digitalWrite(DIN_PIN, LOW);

  gpio_hold_en((gpio_num_t)CS_PIN);
  gpio_hold_en((gpio_num_t)CLK_PIN);
  gpio_hold_en((gpio_num_t)DIN_PIN);
  gpio_deep_sleep_hold_en();

  // 2. Gracefully turn off WiFi radio
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  delay(100);

  // 3. Configure RTC timer wakeup (in microseconds)
  uint64_t sleepUs = (uint64_t)sleepSeconds * 1000000ULL;
  esp_sleep_enable_timer_wakeup(sleepUs);

  // 4. Enter hardware deep sleep
  esp_deep_sleep_start();
}

void checkNightDeepSleep() {
  if (!enableDeepSleep || !timeSynced || !displayPower || showStopwatch) {
    return;
  }

  int hour24 = getHour24();
  long currSecOfDay = getSecondOfDay();
  long endSecOfDay = (long)deepSleepEnd * 3600L;
  bool inSleepWindow = false;
  long sleepSec = 0;

  if (deepSleepStart < deepSleepEnd) {
    inSleepWindow = (hour24 >= deepSleepStart && hour24 < deepSleepEnd);
    sleepSec = endSecOfDay - currSecOfDay;
  } else if (deepSleepStart > deepSleepEnd) {
    inSleepWindow = (hour24 >= deepSleepStart || hour24 < deepSleepEnd);
    if (hour24 >= deepSleepStart) {
      sleepSec = (86400L - currSecOfDay) + endSecOfDay;
    } else {
      sleepSec = endSecOfDay - currSecOfDay;
    }
  }

  if (inSleepWindow && sleepSec >= 60) {
    Serial.println("Night Deep Sleep window reached!");
    enterDeepSleep((unsigned long)sleepSec);
  }
}

void getHoliday() {
  holidayToday = "";
  holidayDescription = "";

  Serial.print("Checking holidays & birthdays for: ");
  Serial.print(currentDay);
  Serial.print("/");
  Serial.println(currentMonth);

  seedDefaultBirthdaysIfMissing();

  String matchedHolidays = "";
  String matchedBirthdays = "";

  // 1) Check dynamic public holidays in /holidays.csv (synced from React website)
  if (ensureSpiffsReady() && SPIFFS.exists(HOLIDAYS_FILE)) {
    File hf = SPIFFS.open(HOLIDAYS_FILE, "r");
    if (hf) {
      while (hf.available()) {
        int d = 0, m = 0;
        String n;
        if (parseCsvEventLine(hf.readStringUntil('\n'), d, m, n) &&
            d == currentDay && m == currentMonth) {
          if (matchedHolidays.length() > 0) matchedHolidays += " & ";
          matchedHolidays += n;
        }
      }
      hf.close();
    }
  }

  // 2) Always check permanent friends' birthdays in /birthdays.csv (NEVER overwritten by holiday sync)
  if (ensureSpiffsReady() && SPIFFS.exists(BIRTHDAYS_FILE)) {
    File bf = SPIFFS.open(BIRTHDAYS_FILE, "r");
    if (bf) {
      while (bf.available()) {
        int d = 0, m = 0;
        String n;
        if (parseCsvEventLine(bf.readStringUntil('\n'), d, m, n) &&
            d == currentDay && m == currentMonth) {
          if (matchedBirthdays.length() > 0) matchedBirthdays += " & ";
          matchedBirthdays += n;
          if (!n.endsWith("Birthday") && !n.endsWith("birthday")) {
            matchedBirthdays += " Birthday";
          }
        }
      }
      bf.close();
    }
  }

  // Combine both if a holiday and a friend's birthday land on the same day!
  if (matchedHolidays.length() > 0 && matchedBirthdays.length() > 0) {
    holidayToday = "   Holiday: " + matchedHolidays + " | Birthday: " + matchedBirthdays;
  } else if (matchedHolidays.length() > 0) {
    holidayToday = "   Holiday: " + matchedHolidays;
  } else if (matchedBirthdays.length() > 0) {
    holidayToday = "   Birthday: " + matchedBirthdays;
  }

  if (holidayToday.length() > 0) {
    Serial.println("Event today: " + holidayToday);
  } else {
    Serial.println("No holiday or birthday today.");
  }
}

void getAQI() {
  WiFiClient client;
  const char *serverHost = "api.openweathermap.org";
  String request =
      "/data/2.5/air_pollution?lat=" + lat + "&lon=" + lon + "&appid=" + apiKey;

  Serial.println("Connecting to AQI API...");

  if (!client.connect(serverHost, 80)) {
    Serial.println("AQI Connection failed!");
    aqiDisplay = " AQI: --";
    return;
  }

  String httpReq = String("GET ") + request + " HTTP/1.1\r\nHost: " + serverHost +
                   "\r\nConnection: close\r\n\r\n";
  client.print(httpReq);

  unsigned long timeout = millis();
  while (!client.available() && (millis() - timeout < 3000)) {
    smartDelay(10);
  }

  String response;
  response.reserve(512);
  while (client.available()) {
    response += client.readString();
  }
  client.stop();

  int aqiIndex = response.indexOf("\"aqi\":");
  if (aqiIndex != -1) {
    int aqiValue = response.substring(aqiIndex + 6, aqiIndex + 7).toInt();
    const char *aqiStatus = "Unknown";
    switch (aqiValue) {
      case 1: aqiStatus = "Good"; break;
      case 2: aqiStatus = "Fair"; break;
      case 3: aqiStatus = "Moderate"; break;
      case 4: aqiStatus = "Poor"; break;
      case 5: aqiStatus = "Very Poor"; break;
    }
    aqiDisplay = "    AQI: " + String(aqiValue) + " (" + aqiStatus + ")";
  } else {
    aqiDisplay = " AQI: --";
  }
  Serial.println(aqiDisplay);
}

// ==========================================================