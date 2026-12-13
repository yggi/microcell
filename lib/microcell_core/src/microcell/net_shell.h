#pragma once
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <WiFi.h>
#include <cstring>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "log.h"
#include "params.h"
#include "storage.h"

namespace mc {

class NetShell;

// Optional HTTP server adapter plugged into NetShell's Core-0 lifecycle
// (e.g. mc::NetHttpSync in net_http_sync.h, or an app-owned AsyncWebServer).
class NetHttpAdapter {
public:
  virtual ~NetHttpAdapter() = default;
  virtual void onStart(NetShell& shell) = 0;
  virtual void onLoop(NetShell& shell) = 0;
  virtual void onStop(NetShell& shell) = 0;
};

struct NetShellConfig {
  const char* apSsid               = "AtomCompanion";
  const char* apPass               = "keycompanion";
  const char* defaultHost          = "keycompanion";
  uint32_t    staTimeoutMs         = 10000;
  uint32_t    taskStack            = 8192;
  UBaseType_t taskPrio             = 1;
  BaseType_t  taskCore             = 0;     // Pin control plane to Core 0 so Core 1 stays dedicated to RT MIDI/UI
  bool        disableWifiPowerSave = false; // Set true for low-latency WebSocket streaming
  uint32_t    staRetryMs           = 30000; // While on the fallback SoftAP, retry the configured STA network this often (0 = never)
};

// Reusable on-demand Wi-Fi / SoftAP / mDNS / ArduinoOTA / UDP-Log control plane.
// Intentionally free of HTTP server library dependencies (<WebServer.h> lives in net_http_sync.h).
// Runs in a dedicated Core 0 task ONLY while Wi-Fi is active; zero overhead in Performance Mode.
class NetShell {
public:
  enum class State : uint8_t { Off = 0, ConnectingSta, RunningSta, RunningAp };

  using OnNetUpFn = void (*)(NetShell& shell, void* ctx);

  NetShell(const Storage& storeRef, ParamRegistry* paramsPtr = nullptr,
           const NetShellConfig& cfg = NetShellConfig{})
      : store(storeRef), params(paramsPtr), cfg(cfg) {
    copyStr(hostBuf, sizeof(hostBuf), cfg.defaultHost);
  }

  void setHttpAdapter(NetHttpAdapter* adapter) { httpAdapter = adapter; }

  void setOnNetUp(OnNetUpFn fn, void* ctx) {
    netUpFn = fn;
    netUpCtx = ctx;
  }

  ParamRegistry* paramRegistry() const { return params; }

  // Persist STA Wi-Fi credentials to NVS and schedule a clean reconnect (if active).
  void saveWifiCredentials(const String& newSsid, const String& newPass, const String& newHost = "") {
    saveWifiConfig(newSsid, newPass, newHost.length() > 0 ? newHost : String(hostBuf));
    if (isActive()) {
      pendingReconnectMs = millis() + 400;
    }
  }

  void requestStop(uint32_t delayMs = 300) {
    if (isActive()) pendingStopMs = millis() + delayMs;
  }

  void requestReboot(uint32_t delayMs = 500) {
    pendingRebootMs = millis() + delayMs;
  }

  void setOtaProgress(bool active, uint8_t pct) {
    otaActive = active;
    otaPercent = pct;
    stateDirty = true;
  }

  void beginOff() {
    loadConfig();
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    state = State::Off;
    stateDirty = true;
  }

  // Non-blocking: spawns the on-demand Core 0 task if not already running.
  void start() {
    if (taskRunning || state != State::Off) return;
    stopRequested = false;
    reconnectRequested = false;
    otaActive = false;
    otaPercent = 0;
    taskRunning = true;
    state = State::ConnectingSta;
    stateDirty = true;

#if CONFIG_FREERTOS_UNICORE
    BaseType_t ok = xTaskCreate(
      &NetShell::netTaskEntry,
      "mc_net_shell",
      cfg.taskStack,
      this,
      cfg.taskPrio,
      &netTaskHdl);
#else
    BaseType_t ok = xTaskCreatePinnedToCore(
      &NetShell::netTaskEntry,
      "mc_net_shell",
      cfg.taskStack,
      this,
      cfg.taskPrio,
      &netTaskHdl,
      cfg.taskCore);
#endif
    if (ok != pdPASS) {
      taskRunning = false;
      state = State::Off;
      netTaskHdl = nullptr;
      logPrintf("NetShell task create failed");
    }
  }

  // Non-blocking: signals the Core 0 task to cleanly tear down Wi-Fi and exit.
  void stop() {
    if (!taskRunning && state == State::Off) return;
    stopRequested = true;
  }

  bool toggle() {
    if (isActive()) {
      stop();
      return false;
    }
    start();
    return true;
  }

  bool isActive() const { return state != State::Off; }
  State currentState() const { return state; }
  bool isOtaActive() const { return otaActive; }
  uint8_t otaProgress() const { return otaPercent; }

  const char* modeLabel() const {
    switch (state) {
      case State::Off:           return "OFF";
      case State::ConnectingSta: return "STA...";
      case State::RunningSta:    return "STA";
      case State::RunningAp:     return "AP";
    }
    return "OFF";
  }

  // Thread-safe fixed-buffer snapshots for Core 1 LCD / OLED / Status JSON
  const char* currentSsid() const { return activeSsidBuf; }
  const char* configuredSsid() const { return staSsidBuf; }
  const char* currentIp() const { return ipBuf; }
  const char* mdnsHost() const { return hostBuf; }

  void notifyConfigChanged() {
    configChanged = true;
    stateDirty = true;
  }

  bool consumeDirty() {
    bool d = stateDirty;
    stateDirty = false;
    return d;
  }

  bool consumeConfigChanged() {
    bool c = configChanged;
    configChanged = false;
    return c;
  }

  bool consumeIpPopup() {
    bool p = ipPopupPending;
    ipPopupPending = false;
    return p;
  }

  static String jsonEscape(const String& in) {
    String out;
    out.reserve(in.length() + 4);
    for (size_t i = 0; i < in.length(); ++i) {
      char c = in.charAt(i);
      if (c == '"' || c == '\\') {
        out += '\\';
        out += c;
      } else if (static_cast<uint8_t>(c) >= 0x20) {
        out += c;
      }
    }
    return out;
  }

private:
  const Storage& store;
  ParamRegistry* params = nullptr;
  NetShellConfig cfg;
  NetHttpAdapter* httpAdapter = nullptr;
  OnNetUpFn netUpFn = nullptr;
  void* netUpCtx = nullptr;

  TaskHandle_t netTaskHdl = nullptr;
  volatile bool taskRunning = false;
  volatile bool stopRequested = false;
  volatile bool reconnectRequested = false;

  volatile State state = State::Off;
  bool servicesStarted = false;
  volatile bool stateDirty = false;
  volatile bool configChanged = false;
  volatile bool ipPopupPending = false;

  volatile bool otaActive = false;
  volatile uint8_t otaPercent = 0;

  uint32_t connectStartMs = 0;
  uint32_t lastStaRetryMs = 0;
  bool staRetryActive = false;
  uint32_t pendingStopMs = 0;
  uint32_t pendingReconnectMs = 0;
  uint32_t pendingRebootMs = 0;

  String staSsid;
  String staPass;
  String hostname;

  // Fixed-size snapshots safe for Core 1 reads while Core 0 runs
  char staSsidBuf[36]    = "";
  char activeSsidBuf[36] = "";
  char hostBuf[36]       = "keycompanion";
  char ipBuf[20]         = "0.0.0.0";

  static void copyStr(char* dst, size_t cap, const char* src) {
    if (!cap) return;
    if (!src) { dst[0] = '\0'; return; }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
  }

  void loadConfig() {
    hostname = cfg.defaultHost;
    store.readSession([this](Preferences& prefs) {
      staSsid = prefs.getString("ssid", "");
      staPass = prefs.getString("pass", "");
      hostname = prefs.getString("host", cfg.defaultHost);
      if (hostname.length() == 0) hostname = cfg.defaultHost;
    });
    copyStr(staSsidBuf, sizeof(staSsidBuf), staSsid.c_str());
    copyStr(hostBuf, sizeof(hostBuf), hostname.c_str());
  }

  void saveWifiConfig(const String& newSsid, const String& newPass, const String& newHost) {
    String h = newHost.length() > 0 ? newHost : String(cfg.defaultHost);
    bool changedSsid = (newSsid != staSsid);
    store.writeSession([&](Preferences& prefs) {
      prefs.putString("ssid", newSsid);
      if (newPass.length() > 0 || changedSsid) {
        prefs.putString("pass", newPass);
        staPass = newPass;
      }
      prefs.putString("host", h);
    });
    staSsid = newSsid;
    hostname = h;
    copyStr(staSsidBuf, sizeof(staSsidBuf), staSsid.c_str());
    copyStr(hostBuf, sizeof(hostBuf), hostname.c_str());
    logPrintf("Wi-Fi config saved (SSID:%s host:%s)", staSsidBuf, hostBuf);
  }

  void beginRadioOnCore0() {
    loadConfig();
    otaActive = false;
    otaPercent = 0;
    pendingStopMs = 0;
    pendingReconnectMs = 0;
    pendingRebootMs = 0;
    copyStr(ipBuf, sizeof(ipBuf), "0.0.0.0");

    if (staSsid.length() > 0) {
      WiFi.mode(WIFI_STA);
      if (cfg.disableWifiPowerSave) esp_wifi_set_ps(WIFI_PS_NONE);
      WiFi.setHostname(hostname.c_str());
      WiFi.begin(staSsid.c_str(), staPass.c_str());
      copyStr(activeSsidBuf, sizeof(activeSsidBuf), staSsid.c_str());
      state = State::ConnectingSta;
      connectStartMs = millis();
      stateDirty = true;
      logPrintf("Wi-Fi STA connecting: %s", staSsidBuf);
    } else {
      startSoftAp();
    }
  }

  void teardownRadioOnCore0() {
    log.setNetworkActive(false);
    if (servicesStarted) {
      if (httpAdapter) httpAdapter->onStop(*this);
      MDNS.end();
      servicesStarted = false;
    }
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    otaActive = false;
    otaPercent = 0;
    pendingStopMs = 0;
    pendingReconnectMs = 0;
  }

  void startSoftAp() {
    WiFi.mode(WIFI_AP);
    if (cfg.disableWifiPowerSave) esp_wifi_set_ps(WIFI_PS_NONE);
    WiFi.softAP(cfg.apSsid, cfg.apPass);
    state = State::RunningAp;
    copyStr(activeSsidBuf, sizeof(activeSsidBuf), cfg.apSsid);
    String ip = WiFi.softAPIP().toString();
    copyStr(ipBuf, sizeof(ipBuf), ip.c_str());
    startServices();
    logPrintf("SoftAP up: %s (%s)", activeSsidBuf, ipBuf);
    stateDirty = true;
    ipPopupPending = true;
    lastStaRetryMs = millis();
    staRetryActive = false;
  }

  // While on the fallback SoftAP, periodically try the configured STA network again (AP stays
  // up in AP+STA mode during the attempt). On success the AP is dropped and services move to STA.
  void serviceStaRetry(uint32_t nowMs) {
    if (cfg.staRetryMs == 0 || staSsid.length() == 0) return;
    if (!staRetryActive) {
      if (nowMs - lastStaRetryMs < cfg.staRetryMs) return;
      staRetryActive = true;
      connectStartMs = nowMs;
      WiFi.mode(WIFI_AP_STA);
      if (cfg.disableWifiPowerSave) esp_wifi_set_ps(WIFI_PS_NONE);
      WiFi.setHostname(hostname.c_str());
      WiFi.begin(staSsid.c_str(), staPass.c_str());
      logPrintf("Retrying Wi-Fi STA: %s", staSsidBuf);
      return;
    }
    if (WiFi.status() == WL_CONNECTED) {
      staRetryActive = false;
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      state = State::RunningSta;
      String ip = WiFi.localIP().toString();
      copyStr(ipBuf, sizeof(ipBuf), ip.c_str());
      copyStr(activeSsidBuf, sizeof(activeSsidBuf), staSsid.c_str());
      // Re-announce mDNS on the new interface
      MDNS.end();
      if (MDNS.begin(hostname.c_str())) MDNS.addService("http", "tcp", 80);
      logPrintf("Wi-Fi STA up after retry: %s (%s.local)", ipBuf, hostBuf);
      stateDirty = true;
      ipPopupPending = true;
    } else if (nowMs - connectStartMs >= cfg.staTimeoutMs) {
      staRetryActive = false;
      lastStaRetryMs = nowMs;
      WiFi.disconnect(false); // keep the AP
      logPrintf("STA retry failed, staying on SoftAP");
    }
  }

  void startServices() {
    if (servicesStarted) return;
    if (MDNS.begin(hostname.c_str())) {
      MDNS.addService("http", "tcp", 80);
    } else {
      logPrintf("mDNS start failed");
    }
    setupArduinoOta();
    if (httpAdapter) {
      httpAdapter->onStart(*this);
    }
    log.setNetworkActive(true);
    servicesStarted = true;
    if (netUpFn) {
      netUpFn(*this, netUpCtx);
    }
  }

  // Unsigned, for development; release builds turn it off (MC_OTA_WIFI=0, docs/releases.md).
  void setupArduinoOta() {
#if defined(MC_OTA_WIFI) && !MC_OTA_WIFI
    return;
#endif
    ArduinoOTA.setHostname(hostname.c_str());
    ArduinoOTA.onStart([this]() {
      setOtaProgress(true, 0);
      logPrintf("ArduinoOTA start");
    });
    ArduinoOTA.onProgress([this](unsigned int progress, unsigned int total) {
      uint8_t pct = total ? static_cast<uint8_t>((progress * 100U) / total) : 0;
      if (pct != otaPercent) {
        setOtaProgress(true, pct);
      }
    });
    ArduinoOTA.onEnd([this]() {
      setOtaProgress(true, 100);
      logPrintf("ArduinoOTA complete, rebooting");
    });
    ArduinoOTA.onError([this](ota_error_t err) {
      setOtaProgress(false, 0);
      logPrintf("ArduinoOTA error %u", static_cast<unsigned>(err));
    });
    ArduinoOTA.begin();
  }

  static void netTaskEntry(void* arg) {
    static_cast<NetShell*>(arg)->runCore0Loop();
  }

  void runCore0Loop() {
    beginRadioOnCore0();

    while (!stopRequested) {
      uint32_t nowMs = millis();

      if (pendingRebootMs && nowMs >= pendingRebootMs) {
        ESP.restart();
      }
      if (pendingStopMs && nowMs >= pendingStopMs) {
        break;
      }
      if (pendingReconnectMs && nowMs >= pendingReconnectMs) {
        pendingReconnectMs = 0;
        teardownRadioOnCore0();
        beginRadioOnCore0();
        vTaskDelay(pdMS_TO_TICKS(10));
        continue;
      }

      if (state == State::ConnectingSta) {
        if (WiFi.status() == WL_CONNECTED) {
          state = State::RunningSta;
          String ip = WiFi.localIP().toString();
          copyStr(ipBuf, sizeof(ipBuf), ip.c_str());
          copyStr(activeSsidBuf, sizeof(activeSsidBuf), staSsid.c_str());
          startServices();
          logPrintf("Wi-Fi STA up: %s (%s.local)", ipBuf, hostBuf);
          stateDirty = true;
          ipPopupPending = true;
        } else if (nowMs - connectStartMs >= cfg.staTimeoutMs) {
          logPrintf("STA timeout -> fallback SoftAP");
          WiFi.disconnect(true);
          startSoftAp();
        }
      } else if (servicesStarted) {
        if (state == State::RunningAp) serviceStaRetry(nowMs);
        if (httpAdapter) httpAdapter->onLoop(*this);
        ArduinoOTA.handle();
      }

      vTaskDelay(pdMS_TO_TICKS(10));
    }

    logPrintf("Wi-Fi disabled (Perf mode)");
    teardownRadioOnCore0();
    state = State::Off;
    stateDirty = true;
    taskRunning = false;
    netTaskHdl = nullptr;
    vTaskDelete(nullptr);
  }
};

} // namespace mc
