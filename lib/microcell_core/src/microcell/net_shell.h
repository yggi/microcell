#pragma once
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Update.h>
#if !defined(MC_NET_SHELL_DISABLE_HTTP) || (MC_NET_SHELL_DISABLE_HTTP == 0)
  #define MC_NET_SHELL_HAS_HTTP 1
  #include <WebServer.h>
#else
  #define MC_NET_SHELL_HAS_HTTP 0
#endif
#include <WiFi.h>
#include <cstring>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "log.h"
#include "params.h"
#include "storage.h"

namespace mc {

#if MC_NET_SHELL_HAS_HTTP
// Minimal built-in fallback Web UI so any microcell device gets Wi-Fi, Params, Logs, and OTA out of the box.
static const char DEFAULT_SHELL_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>microcell Control</title>
<style>body{margin:0;padding:14px;font:14px/1.45 system-ui,sans-serif;background:#0f1217;color:#e5ebf4;max-width:760px;margin:0 auto}
.card{background:#181d25;border:1px solid #2a3240;border-radius:10px;padding:12px;margin-bottom:12px}
h2{margin:0 0 8px;font-size:1rem;color:#38bdf8}pre{background:#090b10;padding:8px;height:180px;overflow:auto;font:12px monospace;color:#b8f3c6}
button{background:#38bdf8;color:#06121c;font-weight:700;border:0;border-radius:6px;padding:6px 11px;cursor:pointer}
input,select{background:#0d1016;color:#e5ebf4;border:1px solid #2a3240;border-radius:6px;padding:5px 7px}</style></head>
<body><div class="card"><h2>microcell Device Console</h2><div id="params"></div></div>
<div class="card"><h2>Logs (UDP :5555)</h2><pre id="logs"></pre></div>
<div class="card"><h2>OTA Update</h2><input id="fw" type="file" accept=".bin"> <button onclick="up()">Flash</button> <span id="m"></span></div>
<script>
async function loadP(){const r=await fetch('/api/params');const ps=await r.json();const el=document.getElementById('params');el.innerHTML='';
ps.forEach(p=>{const d=document.createElement('div');d.style='margin:6px 0';d.innerHTML=`<b>${p.lbl}</b>: <input type="number" min="${p.min}" max="${p.max}" value="${p.val}" onchange="fetch('/api/params',{method:'POST',body:new URLSearchParams({id:'${p.id}',val:this.value})})">`;el.appendChild(d);});}
async function loadL(){const r=await fetch('/api/logs');if(r.ok)document.getElementById('logs').textContent=await r.text();}
function up(){const f=document.getElementById('fw').files[0];if(!f)return;const x=new XMLHttpRequest();x.open('POST','/update',true);
x.onload=()=>document.getElementById('m').textContent=x.status===200?'OK Rebooting':'Err';const fd=new FormData();fd.append('update',f,f.name);x.send(fd);}
loadP();loadL();setInterval(loadL,1500);
</script></body></html>)HTML";
#endif

struct NetShellConfig {
  const char* apSsid               = "AtomCompanion";
  const char* apPass               = "keycompanion";
  const char* defaultHost          = "keycompanion";
  uint32_t    staTimeoutMs         = 10000;
  uint32_t    taskStack            = 8192;
  UBaseType_t taskPrio             = 1;
  BaseType_t  taskCore             = 0; // Pin control plane to Core 0 so Core 1 stays dedicated to RT MIDI/UI
  bool        enableHttpServer     = true;  // Set false (or MC_NET_SHELL_DISABLE_HTTP=1) when app owns port 80
  bool        disableWifiPowerSave = false; // Set true for low-latency WebSocket streaming
};

// Reusable on-demand Wi-Fi / SoftAP / mDNS / OTA / Logs / Params shell.
// Runs in a dedicated Core 0 task ONLY while Wi-Fi is active; zero overhead in Performance Mode.
class NetShell {
public:
  enum class State : uint8_t { Off = 0, ConnectingSta, RunningSta, RunningAp };

#if MC_NET_SHELL_HAS_HTTP
  using MountRoutesFn = void (*)(WebServer& server, NetShell& shell, void* ctx);
#endif
  using OnNetUpFn     = void (*)(NetShell& shell, void* ctx);

  NetShell(const Storage& storeRef, ParamRegistry* paramsPtr = nullptr,
           const NetShellConfig& cfg = NetShellConfig{})
      : store(storeRef), params(paramsPtr), cfg(cfg) {
    copyStr(hostBuf, sizeof(hostBuf), cfg.defaultHost);
  }

#if MC_NET_SHELL_HAS_HTTP
  void setCustomIndexHtml(const char* progmemHtml) { customHtml = progmemHtml; }

  void setRouteMounter(MountRoutesFn fn, void* ctx) {
    mountFn = fn;
    mountCtx = ctx;
  }
#endif

  void setOnNetUp(OnNetUpFn fn, void* ctx) {
    netUpFn = fn;
    netUpCtx = ctx;
  }

  // Persist STA Wi-Fi credentials to NVS and schedule a clean reconnect (if active).
  void saveWifiCredentials(const String& newSsid, const String& newPass, const String& newHost = "") {
    saveWifiConfig(newSsid, newPass, newHost.length() > 0 ? newHost : String(hostBuf));
    if (isActive()) {
      pendingReconnectMs = millis() + 400;
    }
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
#if MC_NET_SHELL_HAS_HTTP
  WebServer server{80};
  const char* customHtml = nullptr;
  MountRoutesFn mountFn = nullptr;
  void* mountCtx = nullptr;
  bool routesRegistered = false;
#endif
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
  size_t otaExpectedBytes = 0;

  uint32_t connectStartMs = 0;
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
#if MC_NET_SHELL_HAS_HTTP
      if (cfg.enableHttpServer) server.stop();
#endif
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
  }

  void startServices() {
    if (servicesStarted) return;
    if (MDNS.begin(hostname.c_str())) {
      MDNS.addService("http", "tcp", 80);
    } else {
      logPrintf("mDNS start failed");
    }
    setupArduinoOta();
#if MC_NET_SHELL_HAS_HTTP
    if (cfg.enableHttpServer) {
      setupWebServer();
    }
#endif
    log.setNetworkActive(true);
    servicesStarted = true;
    if (netUpFn) {
      netUpFn(*this, netUpCtx);
    }
  }

  void setupArduinoOta() {
    ArduinoOTA.setHostname(hostname.c_str());
    ArduinoOTA.onStart([this]() {
      otaActive = true;
      otaPercent = 0;
      stateDirty = true;
      logPrintf("ArduinoOTA start");
    });
    ArduinoOTA.onProgress([this](unsigned int progress, unsigned int total) {
      uint8_t pct = total ? static_cast<uint8_t>((progress * 100U) / total) : 0;
      if (pct != otaPercent) {
        otaPercent = pct;
        stateDirty = true;
      }
    });
    ArduinoOTA.onEnd([this]() {
      otaPercent = 100;
      stateDirty = true;
      logPrintf("ArduinoOTA complete, rebooting");
    });
    ArduinoOTA.onError([this](ota_error_t err) {
      otaActive = false;
      stateDirty = true;
      logPrintf("ArduinoOTA error %u", static_cast<unsigned>(err));
    });
    ArduinoOTA.begin();
  }

#if MC_NET_SHELL_HAS_HTTP
  void setupWebServer() {
    if (!routesRegistered) {
      routesRegistered = true;
      const char* hdrs[] = {"Content-Length"};
      server.collectHeaders(hdrs, 1);

      server.on("/", HTTP_GET, [this]() {
        server.send_P(200, "text/html", customHtml ? customHtml : DEFAULT_SHELL_HTML);
      });

      server.on("/api/params", HTTP_GET, [this]() {
        String j;
        j.reserve(512);
        if (params) params->appendJsonArray(j);
        else j = "[]";
        server.send(200, "application/json", j);
      });

      server.on("/api/params", HTTP_POST, [this]() {
        if (!params) {
          server.send(404, "text/plain", "No params");
          return;
        }
        String id = server.arg("id");
        int32_t val = server.arg("val").toInt();
        if (params->setById(id.c_str(), val)) {
          notifyConfigChanged();
          server.send(200, "text/plain", "OK");
        } else {
          server.send(404, "text/plain", "Unknown param");
        }
      });

      server.on("/api/wifi", HTTP_POST, [this]() {
        saveWifiConfig(server.arg("ssid"), server.arg("pass"), server.arg("host"));
        server.send(200, "text/plain", "Reconnecting");
        pendingReconnectMs = millis() + 400;
      });

      server.on("/api/wifi/off", HTTP_POST, [this]() {
        server.send(200, "text/plain", "Disabling Wi-Fi");
        pendingStopMs = millis() + 300;
      });

      server.on("/api/logs", HTTP_GET, [this]() {
        String out;
        log.dumpTo(out);
        server.send(200, "text/plain", out);
      });

      server.on("/api/logs/clear", HTTP_POST, [this]() {
        log.clear();
        server.send(200, "text/plain", "OK");
      });

      server.on(
        "/update", HTTP_POST,
        [this]() {
          bool ok = !Update.hasError();
          server.send(ok ? 200 : 500, "text/plain", ok ? "OK" : Update.errorString());
          if (ok) {
            otaPercent = 100;
            stateDirty = true;
            logPrintf("Web OTA success, rebooting");
            pendingRebootMs = millis() + 500;
          } else {
            otaActive = false;
            stateDirty = true;
            logPrintf("Web OTA error: %s", Update.errorString());
          }
        },
        [this]() {
          HTTPUpload& up = server.upload();
          if (up.status == UPLOAD_FILE_START) {
            otaActive = true;
            otaPercent = 0;
            otaExpectedBytes = static_cast<size_t>(server.header("Content-Length").toInt());
            stateDirty = true;
            logPrintf("Web OTA start: %s", up.filename.c_str());
            if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
              logPrintf("Update.begin failed: %s", Update.errorString());
            }
          } else if (up.status == UPLOAD_FILE_WRITE) {
            if (Update.write(up.buf, up.currentSize) != up.currentSize) {
              logPrintf("Update.write failed: %s", Update.errorString());
            }
            if (otaExpectedBytes > 0) {
              uint8_t pct = static_cast<uint8_t>(min<size_t>(99, (up.totalSize * 100ULL) / otaExpectedBytes));
              if (pct != otaPercent) {
                otaPercent = pct;
                stateDirty = true;
              }
            }
          } else if (up.status == UPLOAD_FILE_END) {
            if (!Update.end(true)) {
              logPrintf("Update.end failed: %s", Update.errorString());
            }
          } else if (up.status == UPLOAD_FILE_ABORTED) {
            Update.abort();
            otaActive = false;
            stateDirty = true;
            logPrintf("Web OTA aborted");
          }
        });

      if (mountFn) {
        mountFn(server, *this, mountCtx);
      }
    }

    server.begin();
  }
#endif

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
#if MC_NET_SHELL_HAS_HTTP
        if (cfg.enableHttpServer) server.handleClient();
#endif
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
