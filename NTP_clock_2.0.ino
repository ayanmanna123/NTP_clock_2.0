// ESP32-C3 SuperMini pinout for MAX7219:
// GPIO 6  - DataIn (DIN)
// GPIO 7  - LOAD / CS
// GPIO 4  - CLK

#include "Arduino.h"
#include <EEPROM.h>
#include <SPI.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <WebServer.h>
#include <time.h>
#include <esp_sleep.h>
#include "driver/gpio.h"

// FPSTR macro for ESP32
#ifndef FPSTR
#define FPSTR(p) (reinterpret_cast<const __FlashStringHelper *>(p))
#endif

WebServer server(80);
WiFiUDP chimeUdp;

#define CHIME_UDP_PORT 4210
#define CHIME_INTERVAL_MINUTES 60 // 1 = every minute (test mode), 60 = every hour
bool hourlyChimeEnabled = true;
int lastChimeSlot = -1;
bool deepSleepWakeChimePending = false;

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

// Flashlight / Lamp State (Completely separate from clock brightness)
bool lampActive = false;
int lampBrightness = 15; // Independent brightness for Flashlight / Lamp only
int lampCoverage = 100;  // Percentage of matrix LEDs to illuminate (10% to 100%)
int lastDisplayIntensity = -1; // Tracks regular clock display intensity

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
#define ADDR_LAMP_BRIGHT 104
#define ADDR_LAMP_COVERAGE 108
#define ADDR_HOURLY_CHIME 112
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

struct Holiday {
  int day;
  int month;
  const char *name;
  bool isHoliday;
};

// --- Add your holidays here! ---
Holiday holidays[] = {
    {1, 1, "New Year's Day / Vidya Balan Birthday", true},
    {5, 1, "Deepika Padukone Birthday", false},
    {6, 1, "A.R. Rahman & Diljit Dosanjh Birthday", false},
    {10, 1, "Hrithik Roshan Birthday", false},
    {11, 1, "Lal Bahadur Shastri Death Anniversary", false},
    {12, 1, "Swami Vivekananda Birthday", false},
    {13, 1, "Lohri", true},
    {14, 1, "Makar Sankranti / Pongal", true},
    {23, 1, "Netaji Subhash Chandra Bose Birthday", false},
    {26, 1, "Republic Day", true},
    {30, 1, "Mahatma Gandhi Death Anniversary", false},
    {1, 2, "Guru Ravidas Jayanti / Jackie Shroff Birthday", true},
    {5, 2, "Abhishek Bachchan Birthday", false},
    {12, 2, "Maharishi Dayanand Saraswati Jayanti", true},
    {15, 2, "Maha Shivaratri / Randhir Kapoor Birthday", true},
    {17, 2, "Santanu Birthday", false},
    {18, 2, "Manu Bhaker Birthday", false},
    {19, 2, "Chhatrapati Shivaji Maharaj Jayanti", true},
    {25, 2, "Shahid Kapoor Birthday", false},
    {3, 3, "Holika Dahan", true},
    {4, 3, "Holi", true},
    {14, 3, "Aamir Khan Birthday", false},
    {15, 3, "Alia Bhatt Birthday", false},
    {19, 3, "Ajay Birthday", false},
    {21, 3, "Id-ul-Fitr (Ramzan Id)", true},
    {23, 3, "Shaheed Diwas", false},
    {26, 3, "Ram Navami", true},
    {31, 3, "Mahavir Jayanti", true},
    {2, 4, "Ajay Devgn Birthday", false},
    {3, 4, "Good Friday", true},
    {5, 4, "Easter Sunday", true},
    {14, 4, "Ambedkar Jayanti / Baisakhi", true},
    {15, 4, "Vaisakhadi / Bahag Bihu", true},
    {24, 4, "Sachin Tendulkar Birthday", false},
    {1, 5, "May Day / Buddha Purnima", true},
    {9, 5, "Rabindranath Tagore Jayanti", false},
    {20, 5, "N.T. Rama Rao Jr. Birthday", false},
    {27, 5, "Id-ul-Zuha (Bakrid) / Nehru Death Anniversary", true},
    {26, 6, "Muharram / Arjun Kapoor Birthday", true},
    {7, 7, "M.S. Dhoni Birthday", false},
    {16, 7, "Rath Yatra / Katrina Kaif Birthday", true},
    {18, 7, "Priyanka Chopra & Smriti Mandhana Birthday", false},
    {15, 8, "Independence Day", true},
    {16, 8, "Saif Ali Khan Birthday", false},
    {26, 8, "Onam / Milad-un-Nabi", true},
    {28, 8, "Raksha Bandhan", true},
    {29, 8, "Major Dhyan Chand Birthday (National Sports Day)", false},
    {4, 9, "Janmashtami", true},
    {9, 9, "Akshay Kumar Birthday", false},
    {14, 9, "Ganesh Chaturthi", true},
    {17, 9, "Narendra Modi Birthday", false},
    {21, 9, "Kareena Kapoor Birthday", false},
    {28, 9, "Bhagat Singh & Ranbir Kapoor Birthday", false},
    {30, 9, "Ayan Birthday", false},
    {2, 10, "Gandhi Jayanti", true},
    {11, 10, "Amitabh Bachchan Birthday", false},
    {18, 10, "Maha Saptami", true},
    {19, 10, "Maha Ashtami / Maha Navami", true},
    {20, 10, "Dussehra", true},
    {23, 10, "Prabhas Birthday", false},
    {29, 10, "Karwa Chauth", true},
    {1, 11, "Aishwarya Rai Birthday", false},
    {2, 11, "Shah Rukh Khan Birthday", false},
    {5, 11, "Virat Kohli Birthday", false},
    {8, 11, "Diwali (Deepavali)", true},
    {9, 11, "Govardhan Puja", true},
    {11, 11, "Bhai Dooj", true},
    {14, 11, "Children's Day (Nehru Birthday)", false},
    {15, 11, "Chhath Puja", true},
    {24, 11, "Guru Nanak Jayanti", true},
    {6, 12, "Jasprit Bumrah & Ravindra Jadeja Birthday", false},
    {16, 12, "Aniket Birthday", false},
    {25, 12, "Christmas Day / Atal Bihari Vajpayee Birthday", true},
    {27, 12, "Salman Khan Birthday", false}};

const int holidayCount = sizeof(holidays) / sizeof(holidays[0]);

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

// =======================================================================

void checkHourlyChime(); // forward declaration
void setGameModeActive(bool enable, bool persist = true); // forward declaration
void showGameClockPanels(); // forward declaration

void smartDelay(unsigned long ms) {
  unsigned long start = millis();
  while (millis() - start < ms) {
    server.handleClient();
    checkHourlyChime();
    yield();
  }
}

const char ROOT_HTML[] PROGMEM = R"rawhtml(
<!DOCTYPE html>
<html>
<head>
  <meta charset='UTF-8'>
  <meta name='viewport' content='width=device-width, initial-scale=1'>
  <title>NTP Matrix Clock Control</title>
  <link href='https://fonts.googleapis.com/css2?family=Outfit:wght@300;400;600;800&display=swap' rel='stylesheet'>
  <style>
    :root {
      --bg-color: #08090c;
      --card-bg: rgba(20, 22, 33, 0.7);
      --card-border: rgba(255, 255, 255, 0.08);
      --text-main: #f3f4f6;
      --text-sub: #9ca3af;
      --accent-cyan: #00f2fe;
      --accent-blue: #4facfe;
      --accent-glow: rgba(0, 242, 254, 0.3);
    }
    * { box-sizing: border-box; margin: 0; padding: 0; }
    body {
      font-family: 'Outfit', sans-serif;
      background-color: var(--bg-color);
      background-image: radial-gradient(circle at 10% 20%, rgba(30, 20, 50, 0.2) 0%, transparent 40%),
                        radial-gradient(circle at 90% 80%, rgba(20, 40, 60, 0.2) 0%, transparent 40%);
      color: var(--text-main);
      min-height: 100vh;
      display: flex;
      flex-direction: column;
      align-items: center;
      padding: 30px 15px;
    }
    .container {
      width: 100%;
      max-width: 900px;
      display: flex;
      flex-direction: column;
      gap: 25px;
    }
    header {
      text-align: center;
      margin-bottom: 15px;
    }
    h1 {
      font-size: 2.2rem;
      font-weight: 800;
      background: linear-gradient(135deg, #00f2fe 0%, #4facfe 100%);
      -webkit-background-clip: text;
      -webkit-text-fill-color: transparent;
      text-transform: uppercase;
      letter-spacing: 2px;
      margin-bottom: 5px;
      text-shadow: 0 0 30px rgba(0, 242, 254, 0.2);
    }
    .uptime {
      font-size: 0.95rem;
      color: var(--text-sub);
      background: rgba(255, 255, 255, 0.04);
      padding: 5px 12px;
      border-radius: 20px;
      display: inline-block;
      border: 1px solid rgba(255, 255, 255, 0.05);
    }
    .grid {
      display: grid;
      grid-template-columns: 1fr 1fr;
      gap: 25px;
    }
    @media (max-width: 768px) {
      .grid { grid-template-columns: 1fr; }
    }
    .card {
      background: var(--card-bg);
      border: 1px solid var(--card-border);
      border-radius: 20px;
      padding: 25px;
      backdrop-filter: blur(20px);
      box-shadow: 0 10px 30px rgba(0, 0, 0, 0.5);
      transition: all 0.3s ease;
      display: flex;
      flex-direction: column;
    }
    .card:hover {
      border-color: rgba(0, 242, 254, 0.2);
      box-shadow: 0 10px 35px rgba(0, 242, 254, 0.05);
    }
    .card.full-width {
      grid-column: 1 / -1;
    }
    h2 {
      font-size: 1.35rem;
      font-weight: 600;
      margin-bottom: 20px;
      display: flex;
      align-items: center;
      gap: 10px;
      border-bottom: 1px solid rgba(255, 255, 255, 0.08);
      padding-bottom: 12px;
    }
    h2::before {
      content: '';
      display: inline-block;
      width: 4px;
      height: 18px;
      background: linear-gradient(#00f2fe, #4facfe);
      border-radius: 2px;
    }
    .form-group {
      display: flex;
      align-items: center;
      justify-content: space-between;
      margin-bottom: 18px;
    }
    .form-group label:not(.switch-container) {
      font-size: 1.05rem;
      color: var(--text-main);
      cursor: pointer;
      flex: 1;
      padding-right: 15px;
    }
    
    .switch-container {
      position: relative;
      display: inline-block;
      width: 50px;
      height: 26px;
      flex: none;
    }
    .switch-container input { opacity: 0; width: 0; height: 0; position: absolute; }
    .slider {
      position: absolute;
      cursor: pointer;
      top: 0; left: 0; right: 0; bottom: 0;
      background-color: rgba(255, 255, 255, 0.1);
      transition: .4s;
      border-radius: 34px;
      border: 1px solid rgba(255, 255, 255, 0.05);
    }
    .slider:before {
      position: absolute;
      content: "";
      height: 18px; width: 18px;
      left: 3px; bottom: 3px;
      background-color: #fff;
      transition: .4s;
      border-radius: 50%;
      box-shadow: 0 2px 5px rgba(0,0,0,0.3);
    }
    input:checked + .slider {
      background: linear-gradient(135deg, #00f2fe 0%, #4facfe 100%);
      border: none;
    }
    input:checked + .slider:before {
      transform: translateX(24px);
    }
    
    .range-container {
      margin-top: 15px;
    }
    .range-label {
      display: flex;
      justify-content: space-between;
      font-size: 0.95rem;
      color: var(--text-sub);
      margin-bottom: 8px;
    }
    input[type=range] {
      -webkit-appearance: none;
      width: 100%;
      background: rgba(255, 255, 255, 0.1);
      height: 6px;
      border-radius: 3px;
      outline: none;
    }
    input[type=range]::-webkit-slider-thumb {
      -webkit-appearance: none;
      width: 18px; height: 18px;
      border-radius: 50%;
      background: #00f2fe;
      cursor: pointer;
      box-shadow: 0 0 10px #00f2fe;
      transition: transform 0.1s;
    }
    input[type=range]::-webkit-slider-thumb:hover {
      transform: scale(1.2);
    }
    input[type=range]:disabled {
      opacity: 0.3;
    }
    input[type=range]:disabled::-webkit-slider-thumb {
      background: #888;
      box-shadow: none;
      cursor: not-allowed;
    }

    input[type=text], input[type=number] {
      width: 100%;
      padding: 12px;
      border-radius: 10px;
      border: 1px solid rgba(255, 255, 255, 0.1);
      background: rgba(0, 0, 0, 0.2);
      color: #fff;
      font-family: inherit;
      outline: none;
      transition: border-color 0.2s;
      margin-top: 8px;
    }
    input[type=text]:focus, input[type=number]:focus {
      border-color: #00f2fe;
    }

    input[type=submit], button.btn {
      width: 100%;
      padding: 14px;
      border-radius: 12px;
      border: none;
      color: white;
      font-weight: 600;
      font-size: 1rem;
      cursor: pointer;
      transition: all 0.2s ease;
      background: linear-gradient(135deg, #00f2fe 0%, #4facfe 100%);
      box-shadow: 0 4px 15px rgba(0, 242, 254, 0.2);
      text-transform: uppercase;
      letter-spacing: 1px;
    }
    input[type=submit]:hover, button.btn:hover {
      transform: translateY(-2px);
      box-shadow: 0 6px 20px rgba(0, 242, 254, 0.3);
    }
    input[type=submit]:active, button.btn:active {
      transform: translateY(0);
    }

    .stopwatch-display {
      font-size: 3rem;
      font-weight: 800;
      font-family: monospace;
      text-align: center;
      background: rgba(0, 0, 0, 0.3);
      padding: 15px;
      border-radius: 15px;
      border: 1px solid rgba(255, 255, 255, 0.05);
      color: #00f2fe;
      text-shadow: 0 0 15px rgba(0, 242, 254, 0.4);
      margin-bottom: 20px;
      letter-spacing: 2px;
    }
    .stopwatch-controls {
      display: flex;
      gap: 12px;
      margin-bottom: 20px;
    }
    .sw-btn {
      flex: 1;
      padding: 12px;
      border: none;
      border-radius: 10px;
      color: white;
      font-weight: 600;
      cursor: pointer;
      transition: all 0.2s;
    }
    .sw-btn-start {
      background: linear-gradient(135deg, #10b981 0%, #059669 100%);
      box-shadow: 0 4px 12px rgba(16, 185, 129, 0.2);
    }
    .sw-btn-pause {
      background: linear-gradient(135deg, #f59e0b 0%, #d97706 100%);
      box-shadow: 0 4px 12px rgba(245, 158, 11, 0.2);
    }
    .sw-btn-reset {
      background: linear-gradient(135deg, #ef4444 0%, #dc2626 100%);
      box-shadow: 0 4px 12px rgba(239, 68, 68, 0.2);
    }
    .sw-btn:hover {
      transform: translateY(-2px);
      filter: brightness(1.1);
    }
    .sw-btn:active {
      transform: translateY(0);
    }
    .lamp-btn {
      width: 140px;
      height: 140px;
      border-radius: 50%;
      border: 3px solid rgba(255, 255, 255, 0.15);
      background: radial-gradient(circle, rgba(255,255,255,0.08) 0%, rgba(0,0,0,0.3) 100%);
      color: #94a3b8;
      cursor: pointer;
      display: flex;
      flex-direction: column;
      align-items: center;
      justify-content: center;
      transition: all 0.3s cubic-bezier(0.4, 0, 0.2, 1);
      box-shadow: 0 8px 25px rgba(0,0,0,0.4);
    }
    .lamp-btn:hover {
      transform: scale(1.05);
      border-color: rgba(255, 255, 255, 0.3);
    }
    .lamp-btn.active {
      background: radial-gradient(circle, #fef08a 0%, #eab308 60%, #ca8a04 100%);
      color: #713f12;
      border-color: #fde047;
      box-shadow: 0 0 40px rgba(250, 204, 21, 0.6), 0 0 70px rgba(234, 179, 8, 0.3);
      animation: lampPulse 2.5s infinite alternate ease-in-out;
    }
    @keyframes lampPulse {
      0% { box-shadow: 0 0 30px rgba(250, 204, 21, 0.5), 0 0 50px rgba(234, 179, 8, 0.2); }
      100% { box-shadow: 0 0 55px rgba(250, 204, 21, 0.8), 0 0 90px rgba(234, 179, 8, 0.4); }
    }
    .quick-btn {
      padding: 9px 12px;
      background: rgba(255, 255, 255, 0.06);
      border: 1px solid rgba(255, 255, 255, 0.12);
      border-radius: 10px;
      color: var(--text-main);
      font-size: 0.9rem;
      font-weight: 500;
      cursor: pointer;
      transition: all 0.2s;
    }
    .quick-btn:hover {
      background: rgba(255, 255, 255, 0.15);
      border-color: #00f2fe;
      transform: translateY(-1px);
    }
    .ag-dash { display: grid; grid-template-columns: 1fr; gap: 10px; margin-top: 8px; }
    .ag-panel {
      background: rgba(0, 0, 0, 0.30);
      border: 1px solid rgba(255, 255, 255, 0.07);
      border-left: 3px solid var(--ac, #00f2fe);
      border-radius: 12px;
      padding: 10px 11px;
    }
    .ag-hdr {
      display: flex;
      align-items: center;
      justify-content: space-between;
      gap: 6px;
      margin-bottom: 8px;
    }
    .ag-title {
      font-size: 0.72rem;
      font-weight: 800;
      letter-spacing: 0.5px;
      text-transform: uppercase;
      color: var(--ac, #00f2fe);
    }
    .ag-sub { font-size: 0.65rem; color: var(--text-sub); font-weight: 500; }
    .ag-chip {
      font-family: monospace;
      font-size: 0.68rem;
      font-weight: 700;
      padding: 2px 7px;
      border-radius: 999px;
      background: rgba(255, 255, 255, 0.07);
      border: 1px solid rgba(255, 255, 255, 0.14);
      color: var(--ac, #00f2fe);
      white-space: nowrap;
    }
    .ag-kv {
      display: grid;
      grid-template-columns: repeat(2, minmax(0, 1fr));
      gap: 5px 10px;
      font-family: monospace;
      font-size: 0.72rem;
    }
    .ag-item {
      display: flex;
      align-items: baseline;
      justify-content: space-between;
      gap: 6px;
      padding-bottom: 3px;
      border-bottom: 1px dashed rgba(255, 255, 255, 0.05);
    }
    .ag-k { color: var(--text-sub); font-size: 0.67rem; white-space: nowrap; }
    .ag-v { color: #f3f4f6; font-weight: 700; text-align: right; white-space: nowrap; }
    .ag-bars { display: flex; flex-direction: column; gap: 5px; margin-bottom: 8px; }
    .ag-bar-row { display: flex; align-items: center; gap: 7px; font-family: monospace; font-size: 0.66rem; }
    .ag-bar-lbl { width: 58px; color: var(--text-sub); flex: none; }
    .ag-bar-track {
      flex: 1;
      height: 5px;
      border-radius: 999px;
      background: rgba(255, 255, 255, 0.08);
      overflow: hidden;
    }
    .ag-bar-fill {
      height: 100%;
      width: 0%;
      border-radius: 999px;
      background: var(--ac, #00f2fe);
      transition: width 0.25s ease;
    }
    .ag-bar-val { width: 32px; text-align: right; color: #f3f4f6; font-weight: 700; flex: none; }
  </style>
</head>
<body>
  <div class='container'>
    <header>
      <h1>Matrix Clock Console</h1>
      <div class='uptime'>Uptime: %UPTIME%</div>
    </header>

    <div class='grid'>
      <div class='card'>
        <h2>Display Settings</h2>
        <form action='/update' method='GET'>
          <div class='form-group'>
            <label for='power'>System Display Power</label>
            <label class='switch-container'>
              <input type='checkbox' id='power' name='power' value='1' %POWER_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>
          
          <div style='height: 1px; background: rgba(255,255,255,0.08); margin: 15px 0;'></div>

          <div class='form-group'>
            <label for='c12h'>12-Hour Clock Mode</label>
            <label class='switch-container'>
              <input type='checkbox' id='c12h' name='12h' value='1' %C12H_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>
          
          <div class='form-group'>
            <label for='c24h'>24-Hour Clock Mode</label>
            <label class='switch-container'>
              <input type='checkbox' id='c24h' name='24h' value='1' %C24H_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>

          <div class='form-group'>
            <label for='show_date'>Show Calendar Date</label>
            <label class='switch-container'>
              <input type='checkbox' id='show_date' name='date' value='1' %DATE_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>

          <div class='form-group'>
            <label for='show_weather'>Show Weather Details</label>
            <label class='switch-container'>
              <input type='checkbox' id='show_weather' name='weather' value='1' %WEATHER_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>

          <div class='form-group'>
            <label for='show_holiday'>Show Holiday/Birthdays</label>
            <label class='switch-container'>
              <input type='checkbox' id='show_holiday' name='holiday' value='1' %HOLIDAY_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>

          <div class='form-group'>
            <label for='show_buckets'>Show Side Water Drops</label>
            <label class='switch-container'>
              <input type='checkbox' id='show_buckets' name='buckets' value='1' %BUCKETS_CHECKED%>
              <span class='slider'></span>
            </label>
          </div>

          <div style='display: flex; gap: 8px; margin-bottom: 14px;'>
            <button type='button' class='quick-btn' style='flex: 1;' onclick='testBucket("drop","both")'>Test Drop</button>
            <button type='button' class='quick-btn' style='flex: 1;' onclick='testBucket("collide","both")'>Test Collision</button>
            <button type='button' class='quick-btn' style='flex: 1;' onclick='testBucket("drain","both")'>Test Ripple</button>
          </div>
          
          <input type='hidden' name='save_display' value='1'>
          <input type='submit' value='Save Settings' style='margin-top: 10px;'>
        </form>
      </div>

      <div class='card'>
        <h2>Stopwatch</h2>
        <div class='stopwatch-display' id='sw-time'>00:00.00</div>
        
        <div class='stopwatch-controls'>
          <button class='sw-btn sw-btn-start' onclick='controlSW("start")'>Start</button>
          <button class='sw-btn sw-btn-pause' onclick='controlSW("stop")'>Pause</button>
          <button class='sw-btn sw-btn-reset' onclick='controlSW("reset")'>Reset</button>
        </div>

        <div class='form-group'>
          <label for='sw-show-toggle'>Show Stopwatch on Matrix</label>
          <label class='switch-container'>
            <input type='checkbox' id='sw-show-toggle' onchange='toggleSWDisplay(this.checked)' %SW_SHOW_CHECKED%>
            <span class='slider'></span>
          </label>
        </div>
      </div>

      <div class='card'>
        <h2>Flashlight / Lamp</h2>
        <div style='display: flex; flex-direction: column; align-items: center; justify-content: center; padding: 10px 0 16px 0;'>
          <button type='button' id='lamp-power-btn' class='lamp-btn %LAMP_BTN_CLASS%' onclick='toggleLamp()'>
            <span id='lamp-status' style='font-size: 1.4rem; font-weight: 800; letter-spacing: 1px; display: block;'>%LAMP_STATUS%</span>
            <span id='lamp-btn-text' style='font-weight: 600; font-size: 0.95rem; margin-top: 5px; display: block;'>%LAMP_BTN_TEXT%</span>
          </button>
        </div>

        <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 8px;'>
          <div class='range-container' style='width: 100%;'>
            <div class='range-label'>
              <span>LED Coverage (Area)</span>
              <span><span id='lamp-coverage-val'>%LAMP_COVERAGE%</span>%</span>
            </div>
            <input type='range' id='lamp-cov-slider' min='10' max='100' step='5' value='%LAMP_COVERAGE%' oninput='setLampCoverage(this.value)'>
          </div>
        </div>

        <div style='display: flex; gap: 8px; margin-bottom: 15px;'>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampCoverage(25)'>25%</button>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampCoverage(50)'>50%</button>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampCoverage(75)'>75%</button>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampCoverage(100)'>100%</button>
        </div>

        <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 8px;'>
          <div class='range-container' style='width: 100%;'>
            <div class='range-label'>
              <span>Flashlight / Lamp Brightness</span>
              <span id='lamp-brightness-val'>%LAMP_BRIGHTNESS%</span>
            </div>
            <input type='range' id='lamp-slider' min='0' max='15' value='%LAMP_BRIGHTNESS%' oninput='setLampBrightness(this.value)'>
          </div>
        </div>

        <div style='display: flex; gap: 8px; margin-top: 5px;'>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampBrightness(1)'>Soft (1)</button>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampBrightness(7)'>Warm (7)</button>
          <button type='button' class='quick-btn' style='flex: 1;' onclick='setLampBrightness(15)'>Max (15)</button>
        </div>
      </div>

      <div class='card'>
        <h2>Ball Balancing Game</h2>
        <div class='form-group' style='margin-bottom: 12px;'>
          <label for='game-mode-toggle'>
            <span style='display: block;'>Game Mode (Panels 0–1)</span>
            <span style='font-size: 0.78rem; color: var(--text-sub);'>Auto-closes side water drops; clock uses Panels 2–7</span>
          </label>
          <label class='switch-container'>
            <input type='checkbox' id='game-mode-toggle' onchange='toggleGameMode(this.checked)' %GAME_MODE_CHECKED%>
            <span class='slider'></span>
          </label>
        </div>

        <div class='form-group' style='margin-bottom: 12px;'>
          <label style='flex: none; padding-right: 10px;'>AI Mode</label>
          <div style='display: flex; gap: 6px; flex: 1;'>
            <button type='button' id='ai-mode-rl' class='quick-btn' style='flex: 1; padding: 7px 6px; font-size: 0.8rem;' onclick='setAIMode("rl")'>RL Train</button>
            <button type='button' id='ai-mode-smart' class='quick-btn' style='flex: 1; padding: 7px 6px; font-size: 0.8rem;' onclick='setAIMode("smart")'>Smart AI</button>
            <button type='button' id='ai-mode-manual' class='quick-btn' style='flex: 1; padding: 7px 6px; font-size: 0.8rem;' onclick='setAIMode("manual")'>Manual</button>
          </div>
        </div>

        <div style='display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; margin-bottom: 10px; text-align: center;'>
          <div style='background: rgba(0,0,0,0.3); border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; padding: 8px 4px;'>
            <div style='font-size: 0.65rem; color: var(--text-sub); text-transform: uppercase;'>Level</div>
            <div id='game-level' style='font-size: 0.95rem; font-weight: 800; color: #00f2fe;'>1</div>
          </div>
          <div style='background: rgba(0,0,0,0.3); border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; padding: 8px 4px;'>
            <div style='font-size: 0.65rem; color: var(--text-sub); text-transform: uppercase;'>Balls</div>
            <div id='game-balls' style='font-size: 0.95rem; font-weight: 800; color: #f472b6;'>1/3</div>
          </div>
          <div style='background: rgba(0,0,0,0.3); border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; padding: 8px 4px;'>
            <div style='font-size: 0.65rem; color: var(--text-sub); text-transform: uppercase;'>Score</div>
            <div id='game-score' style='font-size: 0.95rem; font-weight: 800; color: #f3f4f6;'>0/10</div>
          </div>
          <div style='background: rgba(0,0,0,0.3); border: 1px solid rgba(255,255,255,0.06); border-radius: 10px; padding: 8px 4px;'>
            <div style='font-size: 0.65rem; color: var(--text-sub); text-transform: uppercase;'>Speed</div>
            <div id='game-speed' style='font-size: 0.95rem; font-weight: 800; color: #34d399;'>1.00x</div>
          </div>
        </div>

        <div style='display: grid; grid-template-columns: repeat(4, 1fr); gap: 8px; margin-bottom: 12px; text-align: center;'>
          <div style='background: rgba(0,0,0,0.22); border: 1px solid rgba(255,255,255,0.05); border-radius: 10px; padding: 6px 4px;'>
            <div style='font-size: 0.62rem; color: var(--text-sub); text-transform: uppercase;'>State</div>
            <div id='game-state' style='font-size: 0.75rem; font-weight: 700; color: #00f2fe;'>OFF</div>
          </div>
          <div style='background: rgba(0,0,0,0.22); border: 1px solid rgba(255,255,255,0.05); border-radius: 10px; padding: 6px 4px;'>
            <div style='font-size: 0.62rem; color: var(--text-sub); text-transform: uppercase;'>Ep / Wins</div>
            <div id='game-ep' style='font-size: 0.78rem; font-weight: 700; color: #f3f4f6;'>0 / 0</div>
          </div>
          <div style='background: rgba(0,0,0,0.22); border: 1px solid rgba(255,255,255,0.05); border-radius: 10px; padding: 6px 4px;'>
            <div style='font-size: 0.62rem; color: var(--text-sub); text-transform: uppercase;'>ε / Brain</div>
            <div id='game-eps' style='font-size: 0.78rem; font-weight: 700; color: #a78bfa;'>0.85 / 0%</div>
          </div>
          <div style='background: rgba(0,0,0,0.22); border: 1px solid rgba(255,255,255,0.05); border-radius: 10px; padding: 6px 4px;'>
            <div style='font-size: 0.62rem; color: var(--text-sub); text-transform: uppercase;'>Best</div>
            <div id='game-best' style='font-size: 0.85rem; font-weight: 800; color: #fbbf24;'>%GAME_BEST_SCORE%</div>
          </div>
        </div>

        <div style='display: flex; gap: 8px; margin-bottom: 12px;'>
          <button type='button' id='game-train-btn' class='quick-btn' style='flex: 1; padding: 10px; border-color: rgba(0,242,254,0.35); color: #00f2fe; font-weight: 600;' onclick='trainRL(25)'>⚡ Train +25 Ep</button>
          <button type='button' id='game-resetai-btn' class='quick-btn' style='flex: 1; padding: 10px; border-color: rgba(239,68,68,0.45); color: #fca5a5; font-weight: 600;' onclick='resetRL()'>↺ Learn From 0</button>
        </div>

        <button type='button' id='game-start-btn' class='btn' style='margin-bottom: 14px;' onclick='gameStart()'>Start Game</button>

        <div style='display: flex; gap: 12px; margin-bottom: 14px;'>
          <button type='button' id='game-btn-left' class='quick-btn' style='flex: 1; padding: 14px; font-size: 1.05rem; font-weight: 700; touch-action: none; user-select: none;'
            onpointerdown='gameHold("left", true)' onpointerup='gameHold("left", false)' onpointercancel='gameHold("left", false)' onpointerleave='gameHold("left", false)'>◄ Left</button>
          <button type='button' id='game-btn-right' class='quick-btn' style='flex: 1; padding: 14px; font-size: 1.05rem; font-weight: 700; touch-action: none; user-select: none;'
            onpointerdown='gameHold("right", true)' onpointerup='gameHold("right", false)' onpointercancel='gameHold("right", false)' onpointerleave='gameHold("right", false)'>Right ►</button>
        </div>

        <div class='range-container' style='margin-top: 0; margin-bottom: 10px;'>
          <div class='range-label'>
            <span>Paddle Position (Drag)</span>
            <span id='game-ctrl-hint' style='font-size: 0.78rem;'>ESP32 AI active</span>
          </div>
          <input type='range' id='game-paddle-slider' min='0' max='100' value='50' oninput='gameSlider(this.value)'>
        </div>

        <details open style='margin-top: 8px; font-size: 0.78rem; color: var(--text-sub);'>
          <summary style='cursor: pointer; color: #00f2fe; font-weight: 700; margin-bottom: 6px;'>Tri-Agent &amp; Real-World Physics Monitor</summary>
          <div class='ag-dash'>

            <div class='ag-panel' style='--ac:#00f2fe;'>
              <div class='ag-hdr'>
                <div>
                  <div class='ag-title'>Agent 1 · Player</div>
                  <div class='ag-sub'>QLearningAgent · Tray Movement</div>
                </div>
                <span class='ag-chip' id='lv-dir'>STAY</span>
              </div>
              <div class='ag-bars'>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>Known</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-know'></div></div><span class='ag-bar-val' id='lv-know'>0%</span></div>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>Coverage</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-cov'></div></div><span class='ag-bar-val' id='lv-cov'>0%</span></div>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>Uniform</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-uni'></div></div><span class='ag-bar-val' id='lv-uni'>0%</span></div>
              </div>
              <div class='ag-kv'>
                <div class='ag-item'><span class='ag-k'>Target Ball</span><b class='ag-v' id='lv-uball' style='color:#f472b6;'>#1 of 1</b></div>
                <div class='ag-item'><span class='ag-k'>Decision</span><b class='ag-v' id='lv-decms'>40 ms</b></div>
                <div class='ag-item'><span class='ag-k'>Alpha (α)</span><b class='ag-v' id='lv-alpha' style='color:#a78bfa;'>0.160</b></div>
                <div class='ag-item'><span class='ag-k'>Gamma (γ)</span><b class='ag-v' id='lv-gamma' style='color:#a78bfa;'>0.95</b></div>
                <div class='ag-item'><span class='ag-k'>Epsilon (ε)</span><b class='ag-v' id='lv-eps' style='color:#a78bfa;'>0.950</b></div>
                <div class='ag-item'><span class='ag-k'>Episodes</span><b class='ag-v' id='lv-ep'>0</b></div>
                <div class='ag-item'><span class='ag-k'>Wins (Rate)</span><b class='ag-v' id='lv-wins' style='color:#34d399;'>0 (0%)</b></div>
                <div class='ag-item'><span class='ag-k'>Catches</span><b class='ag-v' id='lv-catch'>0</b></div>
                <div class='ag-item'><span class='ag-k'>Avg Reward</span><b class='ag-v' id='lv-avgr'>0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Last Ep R</span><b class='ag-v' id='lv-lastr'>0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Win Streak</span><b class='ag-v' id='lv-streak' style='color:#34d399;'>0</b></div>
                <div class='ag-item'><span class='ag-k'>Stagnation</span><b class='ag-v' id='lv-stag'>0 ep</b></div>
              </div>
            </div>

            <div class='ag-panel' style='--ac:#a78bfa;'>
              <div class='ag-hdr'>
                <div>
                  <div class='ag-title'>Agent 2 · Arena &amp; Physics</div>
                  <div class='ag-sub'>MetaQLearningAgent · Every 5 Ep</div>
                </div>
                <span class='ag-chip' id='lv-meta-act'>HOLD</span>
              </div>
              <div class='ag-bars'>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>Q-Cover</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-mcov'></div></div><span class='ag-bar-val' id='lv-meta-cov'>0%</span></div>
              </div>
              <div class='ag-kv'>
                <div class='ag-item'><span class='ag-k'>Decisions</span><b class='ag-v' id='lv-meta-ep'>0</b></div>
                <div class='ag-item'><span class='ag-k'>Epsilon (ε)</span><b class='ag-v' id='lv-meta-eps' style='color:#a78bfa;'>0.900</b></div>
                <div class='ag-item'><span class='ag-k'>Avg Reward</span><b class='ag-v' id='lv-meta-r'>0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Fitness</span><b class='ag-v' id='lv-fit' style='color:#fbbf24;'>0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Ball Count</span><b class='ag-v' id='lv-balls' style='color:#f472b6;'>1 / 3</b></div>
                <div class='ag-item'><span class='ag-k'>Level</span><b class='ag-v' id='lv-lvl'>1</b></div>
                <div class='ag-item'><span class='ag-k'>Tray Width</span><b class='ag-v' id='lv-pw' style='color:#fbbf24;'>3 (1–3)</b></div>
                <div class='ag-item'><span class='ag-k'>Tray Tight</span><b class='ag-v' id='lv-tight'>0%</b></div>
              </div>
            </div>

            <div class='ag-panel' style='--ac:#34d399;'>
              <div class='ag-hdr'>
                <div>
                  <div class='ag-title'>Agent 3 · Speed Controller</div>
                  <div class='ag-sub'>SpeedQLearningAgent · 20ms Mult / 3 Ep Macro</div>
                </div>
                <span class='ag-chip' id='lv-spd-fact'>MULT HOLD</span>
              </div>
              <div class='ag-bars'>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>20ms Q</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-sfcov'></div></div><span class='ag-bar-val' id='lv-spd-fcov'>0%</span></div>
                <div class='ag-bar-row'><span class='ag-bar-lbl'>Macro Q</span><div class='ag-bar-track'><div class='ag-bar-fill' id='bar-scov'></div></div><span class='ag-bar-val' id='lv-spd-cov'>0%</span></div>
              </div>
              <div class='ag-kv'>
                <div class='ag-item'><span class='ag-k'>20ms Dec</span><b class='ag-v' id='lv-spd-fep'>0</b></div>
                <div class='ag-item'><span class='ag-k'>20ms ε</span><b class='ag-v' id='lv-spd-feps' style='color:#34d399;'>0.850</b></div>
                <div class='ag-item'><span class='ag-k'>20ms Avg R</span><b class='ag-v' id='lv-spd-fr'>0.00</b></div>
                <div class='ag-item'><span class='ag-k'>Cadence</span><b class='ag-v' id='lv-spd-ms'>20 ms</b></div>
                <div class='ag-item'><span class='ag-k'>Macro Act</span><b class='ag-v' id='lv-spd-act' style='color:#34d399;'>HOLD</b></div>
                <div class='ag-item'><span class='ag-k'>Macro Dec</span><b class='ag-v' id='lv-spd-ep'>0</b></div>
                <div class='ag-item'><span class='ag-k'>Macro ε</span><b class='ag-v' id='lv-spd-eps' style='color:#34d399;'>0.900</b></div>
                <div class='ag-item'><span class='ag-k'>Macro Avg R</span><b class='ag-v' id='lv-spd-r'>0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Game Speed</span><b class='ag-v' id='lv-gspd' style='color:#34d399;'>1.00×</b></div>
                <div class='ag-item'><span class='ag-k'>Speed Mult</span><b class='ag-v' id='lv-gear' style='color:#34d399;'>1.00×</b></div>
                <div class='ag-item'><span class='ag-k'>Base Tray</span><b class='ag-v' id='lv-pspd'>13.0 c/s</b></div>
                <div class='ag-item'><span class='ag-k'>Eff. Tray</span><b class='ag-v' id='lv-effspd' style='color:#34d399;'>13.0 c/s</b></div>
                <div class='ag-item'><span class='ag-k'>Max Speed</span><b class='ag-v' id='lv-maxspd' style='color:#fbbf24;'>1.00×</b></div>
                <div class='ag-item'><span class='ag-k'>Best 3-Ball</span><b class='ag-v' id='lv-b3spd' style='color:#f472b6;'>0.00×</b></div>
              </div>
            </div>

            <div class='ag-panel' style='--ac:#fbbf24;'>
              <div class='ag-hdr'>
                <div>
                  <div class='ag-title'>Real-World Physics</div>
                  <div class='ag-sub'>Rigid-Sphere · Spin &amp; Friction</div>
                </div>
                <span class='ag-chip' id='lv-grav'>9.81 m/s²</span>
              </div>
              <div class='ag-kv'>
                <div class='ag-item'><span class='ag-k'>Ball Pos</span><b class='ag-v' id='lv-bpos'>0.0, 0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Ball Vel</span><b class='ag-v' id='lv-bvel'>0.0, 0.0</b></div>
                <div class='ag-item'><span class='ag-k'>Ball Spin ω</span><b class='ag-v' id='lv-spin' style='color:#fbbf24;'>0.0 r/s</b></div>
                <div class='ag-item'><span class='ag-k'>Tray Vel</span><b class='ag-v' id='lv-pvx'>0.0 c/s</b></div>
                <div class='ag-item'><span class='ag-k'>Init Vx</span><b class='ag-v' id='lv-ivx'>4.2 c/s</b></div>
                <div class='ag-item'><span class='ag-k'>Init Vy</span><b class='ag-v' id='lv-ivy'>-8.5 r/s</b></div>
                <div class='ag-item'><span class='ag-k'>Wall Rest. e</span><b class='ag-v' id='lv-wdamp'>0.990</b></div>
                <div class='ag-item'><span class='ag-k'>Tray Rest. e</span><b class='ag-v' id='lv-prest'>1.00</b></div>
                <div class='ag-item'><span class='ag-k'>Ball Rest. e</span><b class='ag-v' id='lv-brest'>1.00</b></div>
                <div class='ag-item'><span class='ag-k'>Tray Fric μ</span><b class='ag-v' id='lv-pfric'>0.35</b></div>
                <div class='ag-item'><span class='ag-k'>Wall Fric μ</span><b class='ag-v' id='lv-wfric'>0.08</b></div>
                <div class='ag-item'><span class='ag-k'>Blend (AI)</span><b class='ag-v' id='lv-blend'>0%</b></div>
              </div>
            </div>

            <div class='ag-panel' style='--ac:#94a3b8;'>
              <div class='ag-hdr'>
                <div>
                  <div class='ag-title'>Session &amp; Memory</div>
                  <div class='ag-sub' id='lv-dec'>PURE RL</div>
                </div>
                <span class='ag-chip' id='lv-state'>CLOCK_MODE</span>
              </div>
              <div class='ag-kv'>
                <div class='ag-item'><span class='ag-k'>Round Goal</span><b class='ag-v' id='lv-goal'>0 / 10</b></div>
                <div class='ag-item'><span class='ag-k'>Best Score</span><b class='ag-v' id='lv-best' style='color:#fbbf24;'>0</b></div>
                <div class='ag-item'><span class='ag-k'>1B Win Rate</span><b class='ag-v' id='lv-wr1' style='color:#34d399;'>0% (0)</b></div>
                <div class='ag-item'><span class='ag-k'>2B Win Rate</span><b class='ag-v' id='lv-wr2' style='color:#00f2fe;'>0% (0)</b></div>
                <div class='ag-item'><span class='ag-k'>3B Win Rate</span><b class='ag-v' id='lv-wr3' style='color:#f472b6;'>0% (0)</b></div>
                <div class='ag-item'><span class='ag-k'>Mode</span><b class='ag-v' id='lv-exam' style='color:#a78bfa;'>TRAIN</b></div>
                <div class='ag-item'><span class='ag-k'>Stage Time</span><b class='ag-v' id='lv-stime'>00:00</b></div>
                <div class='ag-item'><span class='ag-k'>Stage Ep</span><b class='ag-v' id='lv-sep'>0</b></div>
                <div class='ag-item' style='grid-column: 1 / -1;'><span class='ag-k'>NVS Save</span><b class='ag-v' id='lv-save' style='color:#34d399;'>0 B</b></div>
              </div>
            </div>

          </div>
        </details>

        <details style='margin-top: 8px; font-size: 0.85rem; color: var(--text-sub);'>
          <summary style='cursor: pointer; color: #00f2fe; font-weight: 600;'>Physics Tuning</summary>
          <div style='margin-top: 10px; display: flex; flex-direction: column; gap: 10px;'>
            <div>
              <div class='range-label'><span>Gravity (m/s²)</span><span id='game-grav-val'>9.81</span></div>
              <input type='range' id='game-grav-slider' min='4' max='24' step='0.1' value='9.81' oninput='document.getElementById("game-grav-val").innerText=parseFloat(this.value).toFixed(2)'>
            </div>
            <div>
              <div class='range-label'><span>Base Horizontal Speed</span><span id='game-spd-val'>4.2</span></div>
              <input type='range' id='game-spd-slider' min='2' max='10' step='0.2' value='4.2' oninput='document.getElementById("game-spd-val").innerText=parseFloat(this.value).toFixed(1)'>
            </div>
            <div>
              <div class='range-label'><span>Bottom Tray Speed</span><span id='game-tray-val'>13.0</span></div>
              <input type='range' id='game-tray-slider' min='6' max='45' step='0.5' value='13.0' oninput='document.getElementById("game-tray-val").innerText=parseFloat(this.value).toFixed(1)'>
            </div>
            <div style='display: flex; gap: 8px;'>
              <button type='button' class='quick-btn' style='flex: 1;' onclick='gameApplyTuning()'>Apply</button>
              <button type='button' class='quick-btn' style='flex: 1;' onclick='gameResetTuning()'>Defaults</button>
            </div>
          </div>
        </details>
      </div>

      <div class='card full-width'>
        <h2>Advanced Configuration</h2>
        <form action='/update' method='GET'>
          <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 5px; margin-bottom: 25px;'>
            <div style='display: flex; align-items: center; justify-content: space-between; width: 100%;'>
              <span style='font-size: 1.05rem;'>Display Custom Banner Text</span>
              <label class='switch-container'>
                <input type='checkbox' id='show_custom' name='show_custom' value='1' %CUSTOM_CHECKED%>
                <span class='slider'></span>
              </label>
            </div>
            <input type='text' name='custom_text' value='%CUSTOM_TEXT%' placeholder='Enter marquee text...'>
          </div>

          <div style='height: 1px; background: rgba(255,255,255,0.08); margin: 15px 0 20px 0;'></div>

          <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 5px;'>
            <div style='display: flex; align-items: center; justify-content: space-between; width: 100%;'>
              <span style='font-size: 1.05rem;'>Auto Brightness Level</span>
              <label class='switch-container'>
                <input type='checkbox' id='auto_bright' name='auto_bright' value='1' onchange='document.getElementById("mb_slider").disabled = this.checked;' %AUTO_BRIGHT_CHECKED%>
                <span class='slider'></span>
              </label>
            </div>
            <div class='range-container' style='width: 100%;'>
              <div class='range-label'>
                <span>Manual Intensity</span>
                <span id='brightness-val'>%BRIGHTNESS_VAL%</span>
              </div>
              <input type='range' id='mb_slider' name='brightness' min='0' max='15' value='%BRIGHTNESS_VAL%' oninput='document.getElementById("brightness-val").innerText=this.value;' %BRIGHTNESS_DISABLED%>
            </div>
          </div>

          <div style='height: 1px; background: rgba(255,255,255,0.08); margin: 20px 0;'></div>

          <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 8px;'>
            <div style='display: flex; align-items: center; justify-content: space-between; width: 100%;'>
              <div>
                <span style='font-size: 1.05rem; display: block;'>Night Deep Sleep Mode</span>
                <span style='font-size: 0.85rem; color: var(--text-sub);'>Hardware powers down ESP32 & display during night hours</span>
              </div>
              <label class='switch-container'>
                <input type='checkbox' id='deep_sleep' name='deep_sleep' value='1' %DEEP_SLEEP_CHECKED%>
                <span class='slider'></span>
              </label>
            </div>
            <div style='display: flex; gap: 15px; width: 100%; margin-top: 5px;'>
              <div style='flex: 1;'>
                <label style='font-size: 0.88rem; color: var(--text-sub); display: block; margin-bottom: 2px;'>Sleep Start (Hour 0-23)</label>
                <input type='number' name='ds_start' min='0' max='23' value='%DS_START%'>
              </div>
              <div style='flex: 1;'>
                <label style='font-size: 0.88rem; color: var(--text-sub); display: block; margin-bottom: 2px;'>Wakeup (Hour 0-23)</label>
                <input type='number' name='ds_end' min='0' max='23' value='%DS_END%'>
              </div>
            </div>
          </div>

          <div style='height: 1px; background: rgba(255,255,255,0.08); margin: 20px 0;'></div>

          <div class='form-group' style='flex-direction: column; align-items: flex-start; gap: 10px;'>
            <div style='display: flex; align-items: center; justify-content: space-between; width: 100%;'>
              <div>
                <span style='font-size: 1.05rem; display: block;'>Hourly PC Broadcast Chime</span>
                <span style='font-size: 0.85rem; color: var(--text-sub);'>Sends a local Wi-Fi UDP notification &amp; beep to PCs every hour (port 4210)</span>
              </div>
              <label class='switch-container'>
                <input type='checkbox' id='hourly_chime' name='hourly_chime' value='1' %HOURLY_CHIME_CHECKED%>
                <span class='slider'></span>
              </label>
            </div>
            <button type='button' class='quick-btn' onclick='testChime()'>Test PC Chime Now</button>
          </div>

          <div style='height: 1px; background: rgba(255,255,255,0.08); margin: 20px 0;'></div>

          <div>
            <span style='font-size: 1.05rem; display: block; margin-bottom: 4px;'>Immediate Deep Sleep</span>
            <span style='font-size: 0.85rem; color: var(--text-sub); display: block; margin-bottom: 12px;'>Instantly power down the ESP32 for a set duration</span>
            <div style='display: flex; gap: 10px; flex-wrap: wrap;'>
              <button type='button' class='sw-btn' style='background: rgba(255,255,255,0.08); padding: 8px 16px; border-radius: 8px; font-size: 0.9rem; cursor: pointer;' onclick='manualSleep(1800)'>30 Mins</button>
              <button type='button' class='sw-btn' style='background: rgba(255,255,255,0.08); padding: 8px 16px; border-radius: 8px; font-size: 0.9rem; cursor: pointer;' onclick='manualSleep(3600)'>1 Hour</button>
              <button type='button' class='sw-btn' style='background: rgba(255,255,255,0.08); padding: 8px 16px; border-radius: 8px; font-size: 0.9rem; cursor: pointer;' onclick='manualSleep(7200)'>2 Hours</button>
              <button type='button' class='sw-btn' style='background: rgba(255,255,255,0.08); padding: 8px 16px; border-radius: 8px; font-size: 0.9rem; cursor: pointer;' onclick='manualSleep(0)'>Until Morning</button>
            </div>
          </div>

          <input type='hidden' name='save_advanced' value='1'>
          <input type='submit' value='Save Adjustments' style='margin-top: 25px;'>
        </form>
      </div>
    </div>
  </div>

  <script>
    let swActive = false;
    let swElapsed = 0;
    let lastSyncTime = 0;
    let swInterval = null;

    function formatTime(ms) {
      const isHours = ms >= 3600000;
      if (isHours) {
        const hours = Math.floor(ms / 3600000);
        const mins = Math.floor((ms % 3600000) / 60000);
        const secs = Math.floor((ms % 60000) / 1000);
        return String(hours).padStart(2, '0') + ':' + 
               String(mins).padStart(2, '0') + ':' + 
               String(secs).padStart(2, '0');
      } else {
        const mins = Math.floor(ms / 60000);
        const secs = Math.floor((ms % 60000) / 1000);
        const cs = Math.floor((ms % 1000) / 10);
        return String(mins).padStart(2, '0') + ':' + 
               String(secs).padStart(2, '0') + '.' + 
               String(cs).padStart(2, '0');
      }
    }

    function updateLocalDisplay() {
      let currentElapsed = swElapsed;
      if (swActive) {
        currentElapsed += (Date.now() - lastSyncTime);
      }
      document.getElementById('sw-time').innerText = formatTime(currentElapsed);
    }

    function syncStatus() {
      fetch('/stopwatch/status')
        .then(response => response.json())
        .then(data => {
          swActive = data.active;
          swElapsed = data.elapsed;
          lastSyncTime = Date.now();
          document.getElementById('sw-show-toggle').checked = data.show;
          updateLocalDisplay();
          
          if (swActive && !swInterval) {
            swInterval = setInterval(updateLocalDisplay, 10);
          } else if (!swActive && swInterval) {
            clearInterval(swInterval);
            swInterval = null;
          }

          fetch('/lamp/status')
            .then(r => r.json())
            .then(lampData => updateLampUI(lampData))
            .catch(() => {});
        });
    }

    function controlSW(action) {
      fetch('/stopwatch?action=' + action)
        .then(() => {
          setTimeout(syncStatus, 50);
        });
    }

    function toggleSWDisplay(show) {
      fetch('/stopwatch?action=toggle_show&show=' + (show ? '1' : '0'))
        .then(() => {
          setTimeout(syncStatus, 50);
        });
    }

    function manualSleep(secs) {
      const promptText = secs > 0 ? ('Enter ESP32 Deep Sleep for ' + (secs/60) + ' minutes?') : 'Enter ESP32 Deep Sleep until morning?';
      if (confirm(promptText)) {
        const param = secs > 0 ? ('seconds=' + secs) : 'until_morning=1';
        fetch('/sleep?' + param)
          .then(res => res.text())
          .then(msg => {
            alert(msg);
            window.location.reload();
          });
      }
    }

    function testChime() {
      fetch('/chime/test')
        .then(r => r.json())
        .then(data => {
          if (!data.ok) alert('Chime broadcast failed');
        })
        .catch(() => alert('Could not reach clock'));
    }

    function testBucket(action, side) {
      fetch('/buckets?action=' + action + '&side=' + side)
        .then(r => r.json())
        .catch(() => alert('Could not reach clock'));
    }

    function toggleLamp() {
      fetch('/lamp?toggle=1')
        .then(r => r.json())
        .then(data => updateLampUI(data));
    }

    function setLampCoverage(val) {
      val = parseInt(val);
      document.getElementById('lamp-coverage-val').innerText = val;
      document.getElementById('lamp-cov-slider').value = val;
      fetch('/lamp?coverage=' + val)
        .then(r => r.json())
        .then(data => updateLampUI(data));
    }

    function setLampBrightness(val) {
      val = parseInt(val);
      document.getElementById('lamp-brightness-val').innerText = val;
      document.getElementById('lamp-slider').value = val;
      fetch('/lamp?brightness=' + val)
        .then(r => r.json())
        .then(data => updateLampUI(data));
    }

    function updateLampUI(data) {
      const btn = document.getElementById('lamp-power-btn');
      const txt = document.getElementById('lamp-btn-text');
      const status = document.getElementById('lamp-status');
      const slider = document.getElementById('lamp-slider');
      const valText = document.getElementById('lamp-brightness-val');
      const covSlider = document.getElementById('lamp-cov-slider');
      const covValText = document.getElementById('lamp-coverage-val');
      if (!btn) return;
      if (data.active) {
        btn.classList.add('active');
        txt.innerText = 'Turn Lamp OFF';
        if (status) status.innerText = 'ON';
      } else {
        btn.classList.remove('active');
        txt.innerText = 'Turn Lamp ON';
        if (status) status.innerText = 'OFF';
      }
      slider.value = data.brightness;
      valText.innerText = data.brightness;
      if (covSlider && data.coverage) {
        covSlider.value = data.coverage;
        covValText.innerText = data.coverage;
      }
    }

    let gameEnabled = false;
    let gameAutoPlay = true;
    let gameAIMode = 'rl';
    let gamePollTimer = null;
    let gamePollInFlight = false;
    let holdKeepTimer = null;
    let activeHoldDir = null;
    let lastSliderSend = 0;

    function formatStageTime(sec) {
      sec = Math.max(0, Math.floor(sec || 0));
      const h = Math.floor(sec / 3600);
      const m = Math.floor((sec % 3600) / 60);
      const s = sec % 60;
      if (h > 0) return h + ':' + String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
      return String(m).padStart(2, '0') + ':' + String(s).padStart(2, '0');
    }

    function formatReqTime(sec) {
      sec = Math.max(0, Math.floor(sec || 0));
      const mins = Math.round(sec / 60);
      return mins + 'm';
    }

    function updateGameUI(data) {
      if (!data) return;
      gameEnabled = !!data.enabled;
      if (typeof data.autoPlay === 'boolean') gameAutoPlay = data.autoPlay;
      if (typeof data.aiMode === 'string') gameAIMode = data.aiMode;
      const modeToggle = document.getElementById('game-mode-toggle');
      if (modeToggle) modeToggle.checked = gameEnabled;

      ['rl', 'smart', 'manual'].forEach(m => {
        const el = document.getElementById('ai-mode-' + m);
        if (!el) return;
        const active = (gameAIMode === m);
        el.style.background = active ? 'linear-gradient(135deg, #00f2fe 0%, #4facfe 100%)' : 'rgba(255,255,255,0.06)';
        el.style.color = active ? '#08090c' : '#f3f4f6';
        el.style.fontWeight = active ? '700' : '500';
        el.style.borderColor = active ? '#00f2fe' : 'rgba(255,255,255,0.12)';
      });

      const btnL = document.getElementById('game-btn-left');
      const btnR = document.getElementById('game-btn-right');
      const psEl = document.getElementById('game-paddle-slider');
      const hint = document.getElementById('game-ctrl-hint');
      const manualOn = gameEnabled && (gameAIMode === 'manual');
      if (btnL) { btnL.disabled = !manualOn; btnL.style.opacity = manualOn ? '1' : '0.45'; }
      if (btnR) { btnR.disabled = !manualOn; btnR.style.opacity = manualOn ? '1' : '0.45'; }
      if (psEl) psEl.disabled = !manualOn;
      if (hint) {
        if (gameAIMode === 'rl') {
          const tw = data.paddleW ? (' · Tray:' + data.paddleW + 'px') : '';
          const a2 = data.metaAct ? (' · A2:' + data.metaAct) : '';
          const a3 = data.spdAct ? (' · A3:' + data.spdAct) : '';
          hint.innerText = 'Tri-Agent RL' + tw + a2 + a3;
        }
        else if (gameAIMode === 'smart') hint.innerText = 'Smart predictive AI active';
        else hint.innerText = 'Keys: ◄/► or A/D, Space = Start';
      }

      const bucketToggle = document.getElementById('show_buckets');
      if (bucketToggle && typeof data.buckets === 'boolean') {
        bucketToggle.checked = data.buckets;
      }

      const stateEl = document.getElementById('game-state');
      const startBtn = document.getElementById('game-start-btn');
      if (stateEl) {
        if (!gameEnabled || data.state === 'CLOCK_MODE') stateEl.innerText = 'OFF';
        else if (data.state === 'GAME_READY') stateEl.innerText = data.countdown ? 'READY!' : 'READY';
        else if (data.state === 'GAME_PLAYING') stateEl.innerText = 'PLAYING';
        else if (data.state === 'GAME_OVER') stateEl.innerText = 'OVER';
        else if (data.state === 'GAME_RESTART') stateEl.innerText = 'RESET';
      }
      if (startBtn) {
        startBtn.disabled = !gameEnabled;
        startBtn.style.opacity = gameEnabled ? '1' : '0.45';
        if (data.state === 'GAME_PLAYING' || data.state === 'GAME_OVER' || (data.state === 'GAME_READY' && data.countdown)) {
          startBtn.innerText = 'Restart Game';
        } else {
          startBtn.innerText = 'Start Game';
        }
      }

      const sc = document.getElementById('game-score');
      const bs = document.getElementById('game-best');
      const sp = document.getElementById('game-speed');
      const lv = document.getElementById('game-level');
      const bl = document.getElementById('game-balls');
      const ep = document.getElementById('game-ep');
      const eps = document.getElementById('game-eps');
      if (sc) sc.innerText = data.score + '/' + (data.target || 10);
      if (bs) bs.innerText = data.best;
      if (sp) sp.innerText = parseFloat(data.speed || 1).toFixed(2) + 'x';
      if (lv) lv.innerText = data.level || 1;
      if (bl) bl.innerText = (data.balls || 1) + '/3';
      if (ep) ep.innerText = (data.ep || 0) + ' / ' + (data.aiWins || 0);
      if (eps) eps.innerText = parseFloat(data.eps || 0).toFixed(2) + ' / ' + (data.knowledge || 0) + '%';

      const setTxt = (id, val) => { const e = document.getElementById(id); if (e) e.innerText = val; };
      const setBar = (id, pct) => {
        const e = document.getElementById(id);
        if (e) e.style.width = Math.max(0, Math.min(100, pct || 0)) + '%';
      };

      // Agent 1 (Player)
      setTxt('lv-dir', data.trayAction || 'STAY');
      setTxt('lv-know', (data.knowledge || 0) + '%');
      setTxt('lv-cov', (data.coverage || 0) + '%');
      setTxt('lv-uni', (data.uniformity || 0) + '%');
      setBar('bar-know', data.knowledge);
      setBar('bar-cov', data.coverage);
      setBar('bar-uni', data.uniformity);
      setTxt('lv-uball', '#' + (data.urgentBall || 1) + ' of ' + (data.balls || 1));
      setTxt('lv-decms', (data.decisionMs || 40) + ' ms');
      setTxt('lv-alpha', parseFloat(data.alpha || 0.16).toFixed(3));
      setTxt('lv-gamma', parseFloat(data.gamma || 0.95).toFixed(2));
      setTxt('lv-eps', parseFloat(data.eps || 0.95).toFixed(3));
      setTxt('lv-ep', data.ep || 0);
      setTxt('lv-wins', (data.aiWins || 0) + ' (' + (data.winRate || 0) + '%)');
      setTxt('lv-catch', data.totalCatches || 0);
      setTxt('lv-avgr', parseFloat(data.avgR || 0).toFixed(1));
      setTxt('lv-lastr', parseFloat(data.lastEpR || 0).toFixed(1));
      setTxt('lv-streak', data.winStreak || 0);
      setTxt('lv-stag', (data.stagnation || 0) + ' ep');

      // Agent 2 (Arena & Physics)
      setTxt('lv-meta-act', data.metaAct || 'HOLD');
      setTxt('lv-meta-cov', (data.metaCov || 0) + '%');
      setBar('bar-mcov', data.metaCov);
      setTxt('lv-meta-ep', data.metaEp || 0);
      setTxt('lv-meta-eps', parseFloat(data.metaEps || 0.90).toFixed(3));
      setTxt('lv-meta-r', parseFloat(data.metaAvgR || 0).toFixed(1));
      setTxt('lv-fit', parseFloat(data.fitness || 0).toFixed(1));
      setTxt('lv-balls', (data.balls || 1) + ' / 3');
      setTxt('lv-lvl', data.level || 1);
      setTxt('lv-pw', (data.paddleW || 3) + ' (' + (data.minTrayW || 1) + '–' + (data.maxTrayW || 3) + ')');
      setTxt('lv-tight', (data.trayTight || 0) + '%');

      // Agent 3 (Speed Controller — 20ms fast mult + 3-ep macro)
      setTxt('lv-spd-fact', data.spdFastAct || 'MULT HOLD');
      setTxt('lv-spd-fcov', (data.spdFastCov || 0) + '%');
      setBar('bar-sfcov', data.spdFastCov);
      setTxt('lv-spd-fep', data.spdFastEp || 0);
      setTxt('lv-spd-feps', parseFloat(data.spdFastEps || 0.85).toFixed(3));
      setTxt('lv-spd-fr', parseFloat(data.spdFastAvgR || 0).toFixed(2));
      setTxt('lv-spd-ms', (data.spdMs || 20) + ' ms');
      setTxt('lv-spd-act', data.spdAct || 'HOLD');
      setTxt('lv-spd-cov', (data.spdCov || 0) + '%');
      setBar('bar-scov', data.spdCov);
      setTxt('lv-spd-ep', data.spdEp || 0);
      setTxt('lv-spd-eps', parseFloat(data.spdEps || 0.90).toFixed(3));
      setTxt('lv-spd-r', parseFloat(data.spdAvgR || 0).toFixed(1));
      setTxt('lv-gspd', parseFloat(data.speed || 1).toFixed(2) + '×');
      setTxt('lv-gear', parseFloat(data.trayGear || 1).toFixed(2) + '×');
      setTxt('lv-pspd', parseFloat(data.paddleSpeed || 13).toFixed(1) + ' c/s');
      setTxt('lv-effspd', parseFloat(data.trayEffSpd || 0).toFixed(1) + ' c/s');
      setTxt('lv-maxspd', parseFloat(data.maxSpeed || 1).toFixed(2) + '×');
      setTxt('lv-b3spd', parseFloat(data.best3Spd || 0).toFixed(2) + '×');

      // Real-World Physics
      setTxt('lv-grav', parseFloat(data.gravity || 9.81).toFixed(2) + ' m/s²');
      setTxt('lv-bpos', parseFloat(data.ballX || 0).toFixed(1) + ', ' + parseFloat(data.ballY || 0).toFixed(1));
      setTxt('lv-bvel', parseFloat(data.ballVx || 0).toFixed(1) + ', ' + parseFloat(data.ballVy || 0).toFixed(1));
      setTxt('lv-spin', parseFloat(data.ballOmega || 0).toFixed(1) + ' r/s');
      setTxt('lv-pvx', parseFloat(data.paddleVx || 0).toFixed(1) + ' c/s');
      setTxt('lv-ivx', parseFloat(data.baseSpeed || 4.2).toFixed(1) + ' c/s');
      setTxt('lv-ivy', parseFloat(data.initVy || -8.5).toFixed(1) + ' r/s');
      setTxt('lv-wdamp', parseFloat(data.wallDamp !== undefined ? data.wallDamp : 0.99).toFixed(3));
      setTxt('lv-prest', parseFloat(data.paddleRest !== undefined ? data.paddleRest : 1).toFixed(2));
      setTxt('lv-brest', parseFloat(data.ballRest !== undefined ? data.ballRest : 1).toFixed(2));
      setTxt('lv-pfric', parseFloat(data.paddleFric !== undefined ? data.paddleFric : 0.35).toFixed(2));
      setTxt('lv-wfric', parseFloat(data.wallFric !== undefined ? data.wallFric : 0.08).toFixed(2));
      setTxt('lv-blend', ((typeof data.reboundBlend === 'number') ? data.reboundBlend : 0) + '%');

      // Session & Memory
      setTxt('lv-state', data.state || 'CLOCK_MODE');
      setTxt('lv-dec', data.aiDecision || 'PURE RL');
      setTxt('lv-goal', (data.score || 0) + ' / ' + (data.target || 10));
      setTxt('lv-best', data.best || 0);
      setTxt('lv-wr1', (data.wr1B || 0) + '% (' + (data.ep1B || 0) + ')');
      setTxt('lv-wr2', (data.wr2B || 0) + '% (' + (data.ep2B || 0) + ')');
      setTxt('lv-wr3', (data.wr3B || 0) + '% (' + (data.ep3B || 0) + ')');
      setTxt('lv-exam', data.examMode ? 'EXAM (Greedy)' : 'TRAIN (Explore)');
      setTxt('lv-stime', formatStageTime(data.stageSec || 0));
      setTxt('lv-sep', String(data.stageEp || 0));
      setTxt('lv-save', (data.saveBytes || 0) + ' B' + (data.saved ? ' (restored)' : ''));

      if (typeof data.gravity === 'number') {
        const gs = document.getElementById('game-grav-slider');
        const gv = document.getElementById('game-grav-val');
        if (gs && document.activeElement !== gs) { gs.value = data.gravity; gv.innerText = data.gravity.toFixed(2); }
      }
      if (typeof data.baseSpeed === 'number') {
        const ss = document.getElementById('game-spd-slider');
        const sv = document.getElementById('game-spd-val');
        if (ss && document.activeElement !== ss) { ss.value = data.baseSpeed; sv.innerText = data.baseSpeed.toFixed(1); }
      }
      if (typeof data.paddleSpeed === 'number') {
        const ts = document.getElementById('game-tray-slider');
        const tv = document.getElementById('game-tray-val');
        if (ts && document.activeElement !== ts) { ts.value = data.paddleSpeed; tv.innerText = data.paddleSpeed.toFixed(1); }
      }

      if (typeof data.paddle === 'number') {
        const ps = document.getElementById('game-paddle-slider');
        if (ps && document.activeElement !== ps) ps.value = data.paddle;
      }

      if (gameEnabled && !gamePollTimer) {
        gamePollTimer = setInterval(pollGameStatus, 350);
      } else if (!gameEnabled && gamePollTimer) {
        clearInterval(gamePollTimer);
        gamePollTimer = null;
      }
    }

    function pollGameStatus() {
      if (gamePollInFlight || activeHoldDir) return;
      gamePollInFlight = true;
      fetch('/game/status')
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {})
        .finally(() => { gamePollInFlight = false; });
    }

    function toggleGameMode(enable) {
      fetch('/game?mode=' + (enable ? '1' : '0'))
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => alert('Could not reach clock'));
    }

    function setAIMode(mode) {
      fetch('/game?aimode=' + encodeURIComponent(mode))
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {});
    }

    function trainRL(eps) {
      const btn = document.getElementById('game-train-btn');
      if (btn) { btn.disabled = true; btn.innerText = 'Training...'; }
      fetch('/game?train=' + parseInt(eps))
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {})
        .finally(() => { if (btn) { btn.disabled = false; btn.innerText = '⚡ Train +25 Ep'; } });
    }

    function resetRL() {
      if (!confirm('Reset the AI brain and start learning from Level 1 (0 episodes)?')) return;
      fetch('/game?reset_ai=1')
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {});
    }

    function toggleAutoPlay(enable) {
      setAIMode(enable ? 'rl' : 'manual');
    }

    function gameStart() {
      if (!gameEnabled) return;
      fetch('/game?action=start')
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {});
    }

    function gameHold(dir, isDown) {
      if (!gameEnabled || gameAutoPlay) return;
      if (isDown) {
        if (activeHoldDir === dir) return;
        activeHoldDir = dir;
        fetch('/game/control?dir=' + dir + '&hold=1&step=' + dir).catch(() => {});
        if (holdKeepTimer) clearInterval(holdKeepTimer);
        holdKeepTimer = setInterval(() => {
          if (activeHoldDir) {
            fetch('/game/control?dir=' + activeHoldDir + '&hold=1').catch(() => {});
          }
        }, 220);
      } else if (activeHoldDir === dir) {
        activeHoldDir = null;
        if (holdKeepTimer) { clearInterval(holdKeepTimer); holdKeepTimer = null; }
        fetch('/game/control?dir=' + dir + '&hold=0').catch(() => {});
      }
    }

    window.addEventListener('pointerup', function() {
      if (activeHoldDir) gameHold(activeHoldDir, false);
    });
    window.addEventListener('pointercancel', function() {
      if (activeHoldDir) gameHold(activeHoldDir, false);
    });

    function gameSlider(val) {
      if (!gameEnabled || gameAutoPlay) return;
      const now = Date.now();
      if (now - lastSliderSend < 40) return;
      lastSliderSend = now;
      fetch('/game/control?pos=' + parseInt(val)).catch(() => {});
    }

    function gameApplyTuning() {
      const g = document.getElementById('game-grav-slider').value;
      const s = document.getElementById('game-spd-slider').value;
      const p = document.getElementById('game-tray-slider').value;
      fetch('/game/config?gravity=' + encodeURIComponent(g) + '&baseSpeed=' + encodeURIComponent(s) + '&paddleSpeed=' + encodeURIComponent(p))
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {});
    }

    function gameResetTuning() {
      fetch('/game/config?reset=1')
        .then(r => r.json())
        .then(data => updateGameUI(data))
        .catch(() => {});
    }

    document.addEventListener('keydown', function(e) {
      if (!gameEnabled || e.repeat) return;
      const tag = (e.target && e.target.tagName) ? e.target.tagName.toLowerCase() : '';
      if (tag === 'input' || tag === 'textarea') return;
      if (e.key === 'ArrowLeft' || e.key === 'a' || e.key === 'A') {
        e.preventDefault();
        gameHold('left', true);
      } else if (e.key === 'ArrowRight' || e.key === 'd' || e.key === 'D') {
        e.preventDefault();
        gameHold('right', true);
      } else if (e.key === ' ' || e.key === 'Enter') {
        e.preventDefault();
        gameStart();
      }
    });

    document.addEventListener('keyup', function(e) {
      if (!gameEnabled) return;
      if (e.key === 'ArrowLeft' || e.key === 'a' || e.key === 'A') {
        gameHold('left', false);
      } else if (e.key === 'ArrowRight' || e.key === 'd' || e.key === 'D') {
        gameHold('right', false);
      }
    });

    syncStatus();
    pollGameStatus();
    setInterval(syncStatus, 2000);
  </script>
</body>
</html>
)rawhtml";

void enterDeepSleep(unsigned long sleepSeconds); // forward declaration
void checkNightDeepSleep(); // forward declaration
void updateBrightness(); // forward declaration
void getTime(); // forward declaration
void getTemperature(); // forward declaration
void getAQI(); // forward declaration
void getHoliday(); // forward declaration

bool resolveRootToken(const String &tok, const String &uptimeStr, String &out) {
  if (tok == "UPTIME") { out = uptimeStr; return true; }
  if (tok == "POWER_CHECKED") { out = displayPower ? "checked" : ""; return true; }
  if (tok == "C12H_CHECKED") { out = show12HourClock ? "checked" : ""; return true; }
  if (tok == "C24H_CHECKED") { out = show24HourClock ? "checked" : ""; return true; }
  if (tok == "DATE_CHECKED") { out = showDate ? "checked" : ""; return true; }
  if (tok == "WEATHER_CHECKED") { out = showWeather ? "checked" : ""; return true; }
  if (tok == "HOLIDAY_CHECKED") { out = showHoliday ? "checked" : ""; return true; }
  if (tok == "BUCKETS_CHECKED") { out = showBuckets ? "checked" : ""; return true; }
  if (tok == "SW_SHOW_CHECKED") { out = showStopwatch ? "checked" : ""; return true; }
  if (tok == "CUSTOM_CHECKED") { out = showCustomText ? "checked" : ""; return true; }
  if (tok == "CUSTOM_TEXT") { out = customText; return true; }
  if (tok == "AUTO_BRIGHT_CHECKED") { out = autoBrightness ? "checked" : ""; return true; }
  if (tok == "BRIGHTNESS_VAL") { out = String(manualBrightness); return true; }
  if (tok == "BRIGHTNESS_DISABLED") { out = autoBrightness ? "disabled" : ""; return true; }
  if (tok == "DEEP_SLEEP_CHECKED") { out = enableDeepSleep ? "checked" : ""; return true; }
  if (tok == "DS_START") { out = String(deepSleepStart); return true; }
  if (tok == "DS_END") { out = String(deepSleepEnd); return true; }
  if (tok == "LAMP_BTN_CLASS") { out = lampActive ? "active" : ""; return true; }
  if (tok == "LAMP_BTN_TEXT") { out = lampActive ? "Turn Lamp OFF" : "Turn Lamp ON"; return true; }
  if (tok == "LAMP_STATUS") { out = lampActive ? "ON" : "OFF"; return true; }
  if (tok == "LAMP_BRIGHTNESS") { out = String(lampBrightness); return true; }
  if (tok == "LAMP_COVERAGE") { out = String(lampCoverage); return true; }
  if (tok == "HOURLY_CHIME_CHECKED") { out = hourlyChimeEnabled ? "checked" : ""; return true; }
  if (tok == "GAME_MODE_CHECKED") { out = gameModeEnabled ? "checked" : ""; return true; }
  if (tok == "GAME_AUTOPLAY_CHECKED") { out = ballGame.isAutoPlay() ? "checked" : ""; return true; }
  if (tok == "GAME_BEST_SCORE") { out = String(ballGame.getHighScore()); return true; }
  return false;
}

void handleRoot() {
  unsigned long uptimeMillis = millis();
  unsigned long days = uptimeMillis / 86400000;
  unsigned long hours = (uptimeMillis / 3600000) % 24;
  unsigned long mins = (uptimeMillis / 60000) % 60;
  unsigned long secs = (uptimeMillis / 1000) % 60;
  String uptimeStr = String(days) + "d " + String(hours) + "h " + String(mins) + "m " + String(secs) + "s";

  // Stream ROOT_HTML in 1 KB chunks to avoid a 36 KB heap allocation on ESP32-C3
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/html; charset=UTF-8", "");

  const char *p = ROOT_HTML;
  const size_t chunkMax = 1024;
  String chunk;
  chunk.reserve(chunkMax + 32);

  while (*p != '\0') {
    if (*p == '%') {
      const char *q = p + 1;
      while (*q != '\0' && *q != '%' && (q - p) < 28 &&
             ((*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9') || *q == '_')) {
        q++;
      }
      if (*q == '%' && q > p + 1) {
        char tokBuf[32];
        size_t tokLen = (size_t)(q - p - 1);
        memcpy(tokBuf, p + 1, tokLen);
        tokBuf[tokLen] = '\0';
        String val;
        if (resolveRootToken(String(tokBuf), uptimeStr, val)) {
          if (chunk.length() + val.length() > chunkMax && chunk.length() > 0) {
            server.sendContent(chunk);
            chunk = "";
          }
          chunk += val;
          p = q + 1;
          continue;
        }
      }
    }
    chunk += *p;
    p++;
    if (chunk.length() >= chunkMax) {
      server.sendContent(chunk);
      chunk = "";
    }
  }
  if (chunk.length() > 0) {
    server.sendContent(chunk);
  }
  server.sendContent("");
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
    hourlyChimeEnabled = server.hasArg("hourly_chime");

    EEPROM.put(ADDR_AUTO_BRIGHT, autoBrightness);
    EEPROM.put(ADDR_MANUAL_BRIGHT, manualBrightness);
    EEPROM.put(ADDR_SHOW_CUSTOM, showCustomText);
    writeEEPROMString(ADDR_CUSTOM_TEXT, customText, 60);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.write(ADDR_HOURLY_CHIME, hourlyChimeEnabled ? 1 : 0);
    EEPROM.commit();
    updateBrightness();
    checkNightDeepSleep();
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

void handleLamp() {
  bool changed = false;
  if (server.hasArg("toggle")) {
    lampActive = !lampActive;
    changed = true;
  } else if (server.hasArg("active")) {
    lampActive = (server.arg("active") == "1" || server.arg("active") == "true");
    changed = true;
  }

  if (server.hasArg("brightness")) {
    int b = server.arg("brightness").toInt();
    if (b < 0) b = 0;
    if (b > 15) b = 15;
    lampBrightness = b;
    EEPROM.put(ADDR_LAMP_BRIGHT, lampBrightness);
    EEPROM.commit();
    changed = true;
  }

  if (server.hasArg("coverage")) {
    int cov = server.arg("coverage").toInt();
    if (cov < 10) cov = 10;
    if (cov > 100) cov = 100;
    lampCoverage = cov;
    EEPROM.put(ADDR_LAMP_COVERAGE, lampCoverage);
    EEPROM.commit();
    changed = true;
  }

  if (changed) {
    if (lampActive) {
      fillLamp(lampCoverage);
      refreshAll();
      sendCmdAll(CMD_SHUTDOWN, 1);
      sendCmdAll(CMD_INTENSITY, lampBrightness);
    } else {
      clr();
      refreshAll();
      lastDisplayIntensity = -1; // Force immediate reapplication of the clock's configured brightness
      updateBrightness();
    }
  }

  String json = "{";
  json += "\"active\":" + String(lampActive ? "true" : "false") + ",";
  json += "\"brightness\":" + String(lampBrightness) + ",";
  json += "\"coverage\":" + String(lampCoverage);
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
  server.send(200, "text/plain", msg);
  delay(500);
  enterDeepSleep(sleepSec);
}

IPAddress getBroadcastIP() {
  uint32_t mask = (uint32_t)WiFi.subnetMask();
  if (mask == 0) {
    return IPAddress(255, 255, 255, 255);
  }
  return IPAddress((uint32_t)WiFi.localIP() | ~mask);
}

void sendHourlyChimeBroadcast(int hour24, int minute, bool isTest) {
  if (WiFi.status() != WL_CONNECTED) return;

  int hour12 = hour24 % 12;
  if (hour12 == 0) hour12 = 12;
  const char *ampm = (hour24 < 12) ? "AM" : "PM";

  char time24Buf[8];
  snprintf(time24Buf, sizeof(time24Buf), "%02d:%02d", hour24, minute);

  char labelBuf[16];
  snprintf(labelBuf, sizeof(labelBuf), "%d:%02d %s", hour12, minute, ampm);

  String payload = "{";
  payload += "\"type\":\"hourly_chime\",";
  payload += "\"hour\":" + String(hour24) + ",";
  payload += "\"minute\":" + String(minute) + ",";
  payload += "\"time24\":\"" + String(time24Buf) + "\",";
  payload += "\"label\":\"" + String(labelBuf) + "\",";
  payload += "\"test\":" + String(isTest ? "true" : "false");
  payload += "}";

  IPAddress bcast = getBroadcastIP();
  chimeUdp.beginPacket(bcast, CHIME_UDP_PORT);
  chimeUdp.print(payload);
  chimeUdp.endPacket();

  Serial.print("Sent UDP chime broadcast to ");
  Serial.print(bcast);
  Serial.print(":");
  Serial.print(CHIME_UDP_PORT);
  Serial.print(" -> ");
  Serial.println(payload);
}

void checkHourlyChime() {
  static unsigned long lastChimeCheckMs = 0;
  if (millis() - lastChimeCheckMs < 500) return;
  lastChimeCheckMs = millis();

  if (!hourlyChimeEnabled || !timeSynced || WiFi.status() != WL_CONNECTED) return;

  long secOfDay = getSecondOfDay();
  int hour24 = (int)(secOfDay / 3600L);
  int minute = (int)((secOfDay % 3600L) / 60L);

  long intervalSec = (long)CHIME_INTERVAL_MINUTES * 60L;
  if (intervalSec < 60L) intervalSec = 60L;
  long catchWindowSec = (CHIME_INTERVAL_MINUTES <= 1) ? 30L : (deepSleepWakeChimePending ? 180L : 60L);

  int currentSlot = (int)(secOfDay / intervalSec);
  long secInSlot = secOfDay % intervalSec;

  if (lastChimeSlot == -1) {
    lastChimeSlot = currentSlot;
    deepSleepWakeChimePending = false;
    if (secInSlot < catchWindowSec) {
      sendHourlyChimeBroadcast(hour24, minute, false);
    }
    return;
  }

  deepSleepWakeChimePending = false;
  if (currentSlot != lastChimeSlot && secInSlot < catchWindowSec) {
    lastChimeSlot = currentSlot;
    sendHourlyChimeBroadcast(hour24, minute, false);
  }
}

void handleTestChime() {
  long secOfDay = getSecondOfDay();
  int hour24 = timeSynced ? (int)(secOfDay / 3600L) : 12;
  int minute = timeSynced ? (int)((secOfDay % 3600L) / 60L) : 0;
  sendHourlyChimeBroadcast(hour24, minute, true);
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", "{\"ok\":true,\"port\":" + String(CHIME_UDP_PORT) + "}");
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
  if (server.hasArg("aimode")) {
    String m = server.arg("aimode");
    if (m == "rl") ballGame.setAIMode(AI_RL);
    else if (m == "smart") ballGame.setAIMode(AI_SMART);
    else if (m == "manual") ballGame.setAIMode(AI_MANUAL);
  } else if (server.hasArg("autoplay")) {
    bool ai = (server.arg("autoplay") == "1" || server.arg("autoplay") == "true");
    ballGame.setAutoPlay(ai);
  }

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

  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", ballGame.getStatusJson(showBuckets));
}

void handleGameStatus() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", ballGame.getStatusJson(showBuckets));
}

void handleGameControl() {
  if (gameModeEnabled) {
    unsigned long nowMs = millis();
    if (server.hasArg("step")) {
      String s = server.arg("step");
      if (s == "left") ballGame.input.queueStepLeft();
      else if (s == "right") ballGame.input.queueStepRight();
    }
    if (server.hasArg("dir") && server.hasArg("hold")) {
      String d = server.arg("dir");
      bool active = (server.arg("hold") == "1" || server.arg("hold") == "true");
      if (d == "left") ballGame.input.setHoldLeft(active, nowMs);
      else if (d == "right") ballGame.input.setHoldRight(active, nowMs);
    }
    if (server.hasArg("pos")) {
      float norm = constrain(server.arg("pos").toFloat() / 100.0f, 0.0f, 1.0f);
      ballGame.input.setTargetNormalized(norm);
    }
    if (server.hasArg("keep")) {
      ballGame.input.keepHoldAlive(nowMs);
    }
  }
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(204, "text/plain", "");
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
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(200, "application/json", ballGame.getStatusJson(showBuckets));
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
  deepSleepWakeChimePending = wokeFromDeepSleep;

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
    EEPROM.get(ADDR_LAMP_BRIGHT, lampBrightness);
    if (lampBrightness < 0 || lampBrightness > 15) lampBrightness = 15;
    EEPROM.get(ADDR_LAMP_COVERAGE, lampCoverage);
    if (lampCoverage < 10 || lampCoverage > 100) lampCoverage = 100;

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
    EEPROM.get(ADDR_LAMP_BRIGHT, lampBrightness);
    if (lampBrightness < 0 || lampBrightness > 15) lampBrightness = 15;
    EEPROM.get(ADDR_LAMP_COVERAGE, lampCoverage);
    if (lampCoverage < 10 || lampCoverage > 100) lampCoverage = 100;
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
    EEPROM.get(ADDR_LAMP_BRIGHT, lampBrightness);
    if (lampBrightness < 0 || lampBrightness > 15) lampBrightness = 15;
    EEPROM.get(ADDR_LAMP_COVERAGE, lampCoverage);
    if (lampCoverage < 10 || lampCoverage > 100) lampCoverage = 100;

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
    lampBrightness = 15;
    lampCoverage = 100;
    uint8_t oldChimeByte = EEPROM.read(110);
    hourlyChimeEnabled = (oldChimeByte != 0);

    if (isnan(minTemp) || minTemp < -50.0 || minTemp > 70.0) minTemp = 100.0;
    if (isnan(maxTemp) || maxTemp < -50.0 || maxTemp > 70.0) maxTemp = -100.0;
    if (manualBrightness < 0 || manualBrightness > 15) manualBrightness = 1;

    EEPROM.put(ADDR_MAGIC, EEPROM_MAGIC_V6);
    EEPROM.put(ADDR_DEEP_SLEEP_EN, enableDeepSleep);
    EEPROM.put(ADDR_DEEP_SLEEP_ST, deepSleepStart);
    EEPROM.put(ADDR_DEEP_SLEEP_END, deepSleepEnd);
    EEPROM.put(ADDR_LAMP_BRIGHT, lampBrightness);
    EEPROM.put(ADDR_LAMP_COVERAGE, lampCoverage);
    EEPROM.write(ADDR_HOURLY_CHIME, hourlyChimeEnabled ? 1 : 0);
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
    EEPROM.put(ADDR_LAMP_BRIGHT, lampBrightness);
    EEPROM.put(ADDR_LAMP_COVERAGE, lampCoverage);
    EEPROM.write(ADDR_HOURLY_CHIME, hourlyChimeEnabled ? 1 : 0);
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
    EEPROM.put(ADDR_LAMP_BRIGHT, lampBrightness);
    EEPROM.put(ADDR_LAMP_COVERAGE, lampCoverage);
    EEPROM.write(ADDR_HOURLY_CHIME, hourlyChimeEnabled ? 1 : 0);
    EEPROM.write(ADDR_SHOW_BUCKETS, showBuckets ? 1 : 0);
    EEPROM.commit();
    Serial.println("Initialized EEPROM to V6 defaults");
  }

  uint8_t chimeByte = EEPROM.read(ADDR_HOURLY_CHIME);
  hourlyChimeEnabled = (chimeByte != 0);

  uint16_t savedHighScore = 0;
  EEPROM.get(ADDR_GAME_HIGHSCORE, savedHighScore);
  if (savedHighScore == 0xFFFF || savedHighScore > 9999) savedHighScore = 0;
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
  server.on("/lamp", handleLamp);
  server.on("/lamp/status", handleLamp);
  server.on("/chime/test", handleTestChime);
  server.on("/buckets", handleBuckets);
  server.on("/game", handleGame);
  server.on("/game/status", handleGameStatus);
  server.on("/game/control", handleGameControl);
  server.on("/game/config", handleGameConfig);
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
void loop() {
  server.handleClient();
  checkHourlyChime();

  // Non-blocking WiFi reconnect check
  static unsigned long lastWifiCheck = 0;
  if (millis() - lastWifiCheck > 10000) {
    lastWifiCheck = millis();
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi disconnected, reconnecting...");
      WiFi.reconnect();
    }
  }

  static bool lastLoopLampActive = false;
  if (lampActive) {
    if (!lastLoopLampActive) {
      fillLamp(lampCoverage);
      refreshAll();
      sendCmdAll(CMD_SHUTDOWN, 1);
      sendCmdAll(CMD_INTENSITY, lampBrightness);
      lastLoopLampActive = true;
    }
    smartDelay(50);
    return;
  }
  lastLoopLampActive = false;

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

    static bool wasDisplayOffInGame = false;
    if (displayPower) {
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
      checkHourlyChime();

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
  client.print("HEAD / HTTP/1.1\r\nHost: www.google.com\r\nConnection: close\r\n\r\n");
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

  client.print(String("GET ") + request + " HTTP/1.1\r\nHost: " + serverHost +
               "\r\nConnection: close\r\n\r\n");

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
  if (lampActive)
    return; // Flashlight/Lamp is active with its own separate brightness; do not touch

  if (!timeSynced && localEpoc == 0)
    return; // Wait until time is synced

  int hour24 = getHour24();

  static bool lastPowerState = true; // true = ON, false = OFF

  int currentIntensity = DAY_INTENSITY;
  bool currentPowerState = displayPower;

  if (autoBrightness && currentPowerState) {
    // Night Mode logic
    if (hour24 >= NIGHT_START || hour24 < NIGHT_END) {
      currentIntensity = NIGHT_INTENSITY;
    }

    // Deep Night Mode logic (follows deep sleep schedule when enabled)
    int offStart = enableDeepSleep ? deepSleepStart : DEEP_NIGHT_START;
    int offEnd = enableDeepSleep ? deepSleepEnd : DEEP_NIGHT_END;
    bool inOffWindow = (offStart < offEnd)
                         ? (hour24 >= offStart && hour24 < offEnd)
                         : (offStart > offEnd && (hour24 >= offStart || hour24 < offEnd));
    if (inOffWindow) {
      currentPowerState = false;
    }
  } else if (currentPowerState) {
    currentIntensity = manualBrightness;
  }

  // Handle Power State (Shutdown/Wakeup)
  if (currentPowerState != lastPowerState) {
    sendCmdAll(CMD_SHUTDOWN, currentPowerState ? 1 : 0);
    lastPowerState = currentPowerState;
    Serial.print("Display Power updated to: ");
    Serial.println(currentPowerState ? "ON" : "OFF");
  }

  // Handle Intensity (only if display is ON)
  static bool lastBucketDimApplied = false;
  bool applyBucketDim = showBuckets && !showStopwatch && !gameModeEnabled;
  if (currentPowerState && ((currentIntensity != lastDisplayIntensity) || (applyBucketDim != lastBucketDimApplied))) {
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
    Serial.print("Clock brightness updated to: ");
    Serial.println(currentIntensity);
  }
}

void enterDeepSleep(unsigned long sleepSeconds) {
  if (sleepSeconds == 0) sleepSeconds = 3600; // Default 1 hour if 0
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
  if (!enableDeepSleep || !timeSynced || !displayPower || showStopwatch || lampActive || gameModeEnabled) {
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

  Serial.print("Checking local holiday for: ");
  Serial.print(currentDay);
  Serial.print("/");
  Serial.println(currentMonth);

  for (int i = 0; i < holidayCount; i++) {
    if (holidays[i].day == currentDay && holidays[i].month == currentMonth) {
      Serial.print("Match found! Name: ");
      Serial.println(holidays[i].name);

      if (holidays[i].isHoliday) {
        holidayToday = "   Holiday: " + String(holidays[i].name);
      } else {
        holidayToday = "   Birthday: " + String(holidays[i].name);
      }
      break;
    }
  }

  if (holidayToday.length() > 0) {
    Serial.println("Local Event Found!");
  } else {
    Serial.println("No local event today.");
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

  client.print(String("GET ") + request + " HTTP/1.1\r\nHost: " + serverHost +
               "\r\nConnection: close\r\n\r\n");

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