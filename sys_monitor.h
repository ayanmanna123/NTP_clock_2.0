#ifndef SYS_MONITOR_H
#define SYS_MONITOR_H

#include <Arduino.h>
#include <math.h>
#if defined(ESP32)
#include <WiFi.h>
#include <SPIFFS.h>
#include <esp_ota_ops.h>
#endif

// =======================================================================
// Independent System Monitor for ESP32-C3
//   Tracks:
//     - CPU active work % (1s rolling window via micros(), excluding idle waits)
//     - CPU frequency (MHz) and internal die temperature (C)
//     - Exact RAM (heap used/total, min free watermark, largest free block)
//     - Exact ROM (sketch used/partition, flash chip size, SPIFFS used/total)
//     - Wi-Fi link (RSSI dBm, quality %, channel, SSID, IP)
//     - App-layer network byte counters (Internet RX/TX + Web LAN TX + live rate)
// =======================================================================

class SystemMonitor {
public:
  SystemMonitor() {}

  void beginLoop() {
    unsigned long nowUs = micros();
    if (loopActive) return;
    loopActive = true;
    loopStartUs = nowUs;
    loopIdleAccumUs = 0;
    inIdle = false;
  }

  void endLoop() {
    if (!loopActive) return;
    unsigned long nowUs = micros();
    if (inIdle) {
      loopIdleAccumUs += (nowUs - idleStartUs);
      inIdle = false;
    }
    unsigned long totalUs = nowUs - loopStartUs;
    unsigned long busyUs = (totalUs > loopIdleAccumUs) ? (totalUs - loopIdleAccumUs) : 0UL;
    windowBusyUs += busyUs;
    loopActive = false;

    unsigned long nowMs = millis();
    if (lastReportMs == 0) {
      lastReportMs = nowMs;
      return;
    }
    unsigned long elapsedMs = nowMs - lastReportMs;
    if (elapsedMs >= 1000UL) {
      float pct = ((float)windowBusyUs * 100.0f) / ((float)elapsedMs * 1000.0f);
      if (pct < 0.0f) pct = 0.0f;
      if (pct > 100.0f) pct = 100.0f;
      cpuBusyPct = pct;

      uint64_t totalNow = inetRxBytes + inetTxBytes + lanTxBytes;
      uint64_t delta = (totalNow >= lastTotalBytes) ? (totalNow - lastTotalBytes) : 0ULL;
      netRateBps = (float)delta * 1000.0f / (float)elapsedMs;
      lastTotalBytes = totalNow;

      windowBusyUs = 0;
      lastReportMs = nowMs;
    }
  }

  void beginIdle() {
    if (!loopActive || inIdle) return;
    idleStartUs = micros();
    inIdle = true;
  }

  void endIdle() {
    if (!loopActive || !inIdle) return;
    loopIdleAccumUs += (micros() - idleStartUs);
    inIdle = false;
  }

  void addInetTx(size_t bytes) { inetTxBytes += (uint64_t)bytes; }
  void addInetRx(size_t bytes) { inetRxBytes += (uint64_t)bytes; }
  void addLanTx(size_t bytes)  { lanTxBytes  += (uint64_t)bytes; }

  float getCpuBusyPct() const { return cpuBusyPct; }

  String getStatusJson(const char *modeLabel) const {
    String json;
    json.reserve(512);

#if defined(ESP32)
    uint32_t heapTotal = ESP.getHeapSize();
    uint32_t heapFree  = ESP.getFreeHeap();
    uint32_t heapUsed  = (heapTotal >= heapFree) ? (heapTotal - heapFree) : 0U;
    uint32_t heapMin   = ESP.getMinFreeHeap();
    uint32_t heapMax   = ESP.getMaxAllocHeap();
    uint32_t cpuMhz    = ESP.getCpuFreqMHz();

    float chipTemp = temperatureRead();
    if (!isfinite(chipTemp)) chipTemp = 0.0f;

    uint32_t sketchUsed = ESP.getSketchSize();
    const esp_partition_t *runningPart = esp_ota_get_running_partition();
    uint32_t sketchMax  = (runningPart && runningPart->size > 0)
                            ? runningPart->size
                            : (sketchUsed + ESP.getFreeSketchSpace());
    uint32_t flashSize  = ESP.getFlashChipSize();

    size_t spiffsTotal = SPIFFS.totalBytes();
    size_t spiffsUsed  = (spiffsTotal > 0) ? SPIFFS.usedBytes() : 0;

    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    int rssi = wifiOk ? WiFi.RSSI() : -100;
    int wifiPct = 0;
    if (wifiOk) {
      if (rssi <= -100) wifiPct = 0;
      else if (rssi >= -50) wifiPct = 100;
      else wifiPct = 2 * (rssi + 100);
    }
    int channel = wifiOk ? WiFi.channel() : 0;
    String ssid = wifiOk ? WiFi.SSID() : String("--");
    ssid.replace("\\", "");
    ssid.replace("\"", "");
    String ip = wifiOk ? WiFi.localIP().toString() : String("0.0.0.0");
#else
    uint32_t heapTotal = 0, heapFree = 0, heapUsed = 0, heapMin = 0, heapMax = 0, cpuMhz = 0;
    float chipTemp = 0.0f;
    uint32_t sketchUsed = 0, sketchMax = 0, flashSize = 0;
    size_t spiffsTotal = 0, spiffsUsed = 0;
    bool wifiOk = false;
    int rssi = -100, wifiPct = 0, channel = 0;
    String ssid = "--", ip = "0.0.0.0";
#endif

    json += "{";
    json += "\"mode\":\"" + String(modeLabel ? modeLabel : "CLOCK") + "\",";
    json += "\"cpuPct\":" + String(cpuBusyPct, 1) + ",";
    json += "\"cpuMhz\":" + String(cpuMhz) + ",";
    json += "\"tempC\":" + String(chipTemp, 1) + ",";
    json += "\"ramUsed\":" + String(heapUsed) + ",";
    json += "\"ramFree\":" + String(heapFree) + ",";
    json += "\"ramTotal\":" + String(heapTotal) + ",";
    json += "\"ramMinFree\":" + String(heapMin) + ",";
    json += "\"ramMaxBlk\":" + String(heapMax) + ",";
    json += "\"romUsed\":" + String(sketchUsed) + ",";
    json += "\"romMax\":" + String(sketchMax) + ",";
    json += "\"flashTotal\":" + String(flashSize) + ",";
    json += "\"spiffsUsed\":" + String((unsigned long)spiffsUsed) + ",";
    json += "\"spiffsTotal\":" + String((unsigned long)spiffsTotal) + ",";
    json += "\"wifiOk\":" + String(wifiOk ? "true" : "false") + ",";
    json += "\"rssi\":" + String(rssi) + ",";
    json += "\"wifiPct\":" + String(wifiPct) + ",";
    json += "\"ch\":" + String(channel) + ",";
    json += "\"ssid\":\"" + ssid + "\",";
    json += "\"ip\":\"" + ip + "\",";
    json += "\"inetRx\":" + String((unsigned long long)inetRxBytes) + ",";
    json += "\"inetTx\":" + String((unsigned long long)inetTxBytes) + ",";
    json += "\"lanTx\":" + String((unsigned long long)lanTxBytes) + ",";
    json += "\"netRate\":" + String(netRateBps, 0);
    json += "}";
    return json;
  }

private:
  bool          loopActive      = false;
  bool          inIdle          = false;
  unsigned long loopStartUs     = 0;
  unsigned long idleStartUs     = 0;
  unsigned long loopIdleAccumUs = 0;
  unsigned long windowBusyUs    = 0;
  unsigned long lastReportMs    = 0;
  float         cpuBusyPct      = 0.0f;

  uint64_t inetRxBytes    = 0;
  uint64_t inetTxBytes    = 0;
  uint64_t lanTxBytes     = 0;
  uint64_t lastTotalBytes = 0;
  float    netRateBps     = 0.0f;
};

#endif // SYS_MONITOR_H
