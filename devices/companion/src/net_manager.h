#pragma once
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Preferences.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include "midi_router.h"
#include "remote_log.h"

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>KeyCompanion Config</title>
<style>
  :root{--bg:#0f1217;--card:#181d25;--bd:#2a3240;--fg:#e5ebf4;--mut:#8b97ab;--acc:#38bdf8;--ok:#22c55e;--warn:#f59e0b;--err:#ef4444;}
  *{box-sizing:border-box}
  body{margin:0;padding:16px;font:14px/1.45 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--fg);max-width:860px;margin:0 auto}
  h1{font-size:1.3rem;margin:0 0 12px;display:flex;justify-content:space-between;align-items:center;gap:8px}
  h2{font-size:1rem;margin:0 0 10px;color:var(--acc)}
  .pill{font-size:.75rem;padding:3px 9px;border-radius:99px;background:#1f2937;color:var(--ok);border:1px solid var(--bd)}
  .card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:14px;margin-bottom:14px}
  .grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:8px}
  .ch{display:flex;align-items:center;justify-content:space-between;gap:6px;background:#11151c;border:1px solid var(--bd);border-radius:7px;padding:6px 8px}
  .ch.pad{border-color:#2c4d66}
  label{font-size:.82rem;color:var(--mut);display:block;margin-bottom:3px}
  select,input[type=text],input[type=password],input[type=file]{background:#0d1016;color:var(--fg);border:1px solid var(--bd);border-radius:6px;padding:6px 8px;font:inherit}
  .row{display:flex;flex-wrap:wrap;gap:10px;align-items:end;margin-bottom:8px}
  .row>div{flex:1;min-width:160px}
  .row input[type=text],.row input[type=password]{width:100%}
  button{background:var(--acc);color:#06121c;font-weight:700;border:0;border-radius:7px;padding:8px 14px;cursor:pointer;font:inherit}
  button.sec{background:#252d3b;color:var(--fg)}
  button.danger{background:var(--err);color:#fff}
  button:disabled{opacity:.5;cursor:default}
  pre{background:#090b10;border:1px solid var(--bd);border-radius:7px;padding:10px;height:210px;overflow:auto;margin:0;font:12px/1.4 ui-monospace,SFMono-Regular,Menlo,monospace;color:#b8f3c6}
  .bar{height:10px;background:#0d1016;border:1px solid var(--bd);border-radius:6px;overflow:hidden;margin-top:8px}
  .bar>div{height:100%;width:0%;background:var(--ok);transition:width .15s}
  .msg{font-size:.82rem;color:var(--mut);margin-left:8px}
</style>
</head>
<body>
<h1><span>AtomS3R KeyCompanion</span><span id="status" class="pill">Loading...</span></h1>

<div class="card">
  <h2>1. MIDI Routing Matrix (Per Channel)</h2>
  <div id="routes" class="grid"></div>
  <div style="margin-top:10px">
    <button onclick="saveRoutes()">Save Routes to NVS</button>
    <span id="routeMsg" class="msg"></span>
  </div>
</div>

<div class="card">
  <h2>2. Wi-Fi &amp; mDNS Settings</h2>
  <div class="row">
    <div><label>STA SSID</label><input id="ssid" type="text" placeholder="Wi-Fi network"></div>
    <div><label>STA Password</label><input id="pass" type="password" placeholder="Leave blank to keep"></div>
    <div><label>mDNS Hostname</label><input id="host" type="text" placeholder="keycompanion"></div>
  </div>
  <div>
    <button onclick="saveWifi()">Save &amp; Reconnect</button>
    <button class="danger" style="margin-left:8px" onclick="disableWifi()">Disable Wi-Fi (Perf Mode)</button>
    <span id="wifiMsg" class="msg"></span>
  </div>
</div>

<div class="card">
  <h2 style="display:flex;justify-content:space-between;align-items:center">
    <span>3. Live Log Console (UDP :5555)</span>
    <button class="sec" style="padding:4px 10px;font-size:.8rem" onclick="clearLogs()">Clear</button>
  </h2>
  <pre id="logs"></pre>
</div>

<div class="card">
  <h2>4. Firmware Update (OTA .bin)</h2>
  <div class="row">
    <div><input id="fw" type="file" accept=".bin"></div>
    <div style="flex:0"><button id="upBtn" onclick="uploadFw()">Upload &amp; Flash</button></div>
  </div>
  <div class="bar"><div id="otaBar"></div></div>
  <div id="otaMsg" class="msg" style="margin:6px 0 0"></div>
</div>

<script>
const OPTS = [['0','SAM'],['1','L6max'],['2','Ext'],['3','SAM+Ext']];
const PAD_CHS = new Set([1,2,3,4,5,6,7,10]);

function buildMatrix(routes){
  const el = document.getElementById('routes');
  el.innerHTML = '';
  for(let ch=1; ch<=16; ch++){
    const d = document.createElement('div');
    d.className = 'ch' + (PAD_CHS.has(ch) ? ' pad' : '');
    const lbl = document.createElement('span');
    lbl.textContent = ch===10 ? 'CH10 (Drums)' : ('CH' + String(ch).padStart(2,'0'));
    const sel = document.createElement('select');
    sel.id = 'ch'+ch;
    for(const [v,t] of OPTS){
      const o = document.createElement('option');
      o.value = v; o.textContent = t;
      if(String(routes[ch-1]||0) === v) o.selected = true;
      sel.appendChild(o);
    }
    d.appendChild(lbl); d.appendChild(sel); el.appendChild(d);
  }
}

async function loadStatus(){
  try{
    const r = await fetch('/api/status');
    const s = await r.json();
    document.getElementById('status').textContent = `${s.mode} ${s.ip} | ${s.host}.local | USB:${s.usb?'OK':'WAIT'}`;
    document.getElementById('ssid').value = s.ssid || '';
    document.getElementById('host').value = s.host || 'keycompanion';
    buildMatrix(s.routes || []);
  }catch(e){}
}

async function saveRoutes(){
  const vals = [];
  for(let ch=1; ch<=16; ch++) vals.push(document.getElementById('ch'+ch).value);
  const res = await fetch('/api/routes', {
    method:'POST',
    headers:{'Content-Type':'application/x-www-form-urlencoded'},
    body:'r='+encodeURIComponent(vals.join(','))
  });
  document.getElementById('routeMsg').textContent = res.ok ? 'Saved!' : 'Error saving';
}

async function saveWifi(){
  const body = new URLSearchParams({
    ssid: document.getElementById('ssid').value.trim(),
    pass: document.getElementById('pass').value,
    host: document.getElementById('host').value.trim() || 'keycompanion'
  });
  const res = await fetch('/api/wifi', {method:'POST', body});
  document.getElementById('wifiMsg').textContent = res.ok ? 'Saved; reconnecting...' : 'Save failed';
}

async function disableWifi(){
  if(!confirm('Disable Wi-Fi and return to low-latency Performance Mode?')) return;
  await fetch('/api/wifi/off', {method:'POST'});
  document.getElementById('wifiMsg').textContent = 'Wi-Fi shutting down...';
}

async function refreshLogs(){
  try{
    const r = await fetch('/api/logs');
    if(!r.ok) return;
    const pre = document.getElementById('logs');
    const atBottom = pre.scrollTop + pre.clientHeight >= pre.scrollHeight - 20;
    pre.textContent = await r.text();
    if(atBottom) pre.scrollTop = pre.scrollHeight;
  }catch(e){}
}

async function clearLogs(){
  await fetch('/api/logs/clear', {method:'POST'});
  refreshLogs();
}

function uploadFw(){
  const f = document.getElementById('fw').files[0];
  if(!f){ document.getElementById('otaMsg').textContent='Select a .bin file first.'; return; }
  const btn = document.getElementById('upBtn');
  btn.disabled = true;
  const xhr = new XMLHttpRequest();
  xhr.open('POST', '/update', true);
  xhr.upload.onprogress = e => {
    if(e.lengthComputable){
      const pct = Math.round(e.loaded * 100 / e.total);
      document.getElementById('otaBar').style.width = pct + '%';
      document.getElementById('otaMsg').textContent = 'Uploading ' + pct + '%...';
    }
  };
  xhr.onload = () => {
    btn.disabled = false;
    document.getElementById('otaMsg').textContent = xhr.status===200 ? 'Flash OK! Rebooting...' : ('Flash failed: '+xhr.responseText);
  };
  xhr.onerror = () => { btn.disabled = false; document.getElementById('otaMsg').textContent = 'Upload error'; };
  const fd = new FormData();
  fd.append('update', f, f.name);
  xhr.send(fd);
}

loadStatus();
refreshLogs();
setInterval(refreshLogs, 1500);
</script>
</body>
</html>)HTML";

class NetManager {
public:
  enum class State : uint8_t { Off = 0, ConnectingSta, RunningSta, RunningAp };

  static constexpr const char* AP_SSID     = "AtomCompanion";
  static constexpr const char* AP_PASS     = "keycompanion";
  static constexpr uint32_t STA_TIMEOUT_MS = 10000;

  explicit NetManager(MidiRouter& routerRef) : router(routerRef) {}

  void beginOff() {
    loadConfig();
    WiFi.persistent(false);
    WiFi.mode(WIFI_OFF);
    state = State::Off;
    stateDirty = true;
  }

  void start() {
    if (state != State::Off) return;
    loadConfig();
    otaActive = false;
    otaPercent = 0;
    pendingStopMs = 0;
    pendingReconnectMs = 0;
    pendingRebootMs = 0;

    if (staSsid.length() > 0) {
      WiFi.mode(WIFI_STA);
      WiFi.setHostname(hostname.c_str());
      WiFi.begin(staSsid.c_str(), staPass.c_str());
      state = State::ConnectingSta;
      connectStartMs = millis();
      stateDirty = true;
      logPrintf("Wi-Fi STA connecting: %s", staSsid.c_str());
    } else {
      startSoftAp();
    }
  }

  void stop() {
    if (state == State::Off) return;
    logPrintf("Wi-Fi disabled (Perf mode)");
    remoteLog.setNetworkActive(false);
    if (servicesStarted) {
      server.stop();
      MDNS.end();
      servicesStarted = false;
    }
    WiFi.softAPdisconnect(true);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    state = State::Off;
    otaActive = false;
    otaPercent = 0;
    pendingStopMs = 0;
    pendingReconnectMs = 0;
    stateDirty = true;
  }

  void toggle() {
    if (isActive()) stop();
    else start();
  }

  void setUsbStatus(bool usbConn, bool dawAct) {
    usbConnected = usbConn;
    dawActive = dawAct;
  }

  void task(uint32_t nowMs) {
    if (state == State::Off) return;

    if (pendingRebootMs && nowMs >= pendingRebootMs) {
      ESP.restart();
    }
    if (pendingStopMs && nowMs >= pendingStopMs) {
      stop();
      return;
    }
    if (pendingReconnectMs && nowMs >= pendingReconnectMs) {
      pendingReconnectMs = 0;
      stop();
      start();
      return;
    }

    if (state == State::ConnectingSta) {
      if (WiFi.status() == WL_CONNECTED) {
        state = State::RunningSta;
        ipStr = WiFi.localIP().toString();
        activeSsid = staSsid;
        startServices();
        logPrintf("Wi-Fi STA up: %s (%s.local)", ipStr.c_str(), hostname.c_str());
        stateDirty = true;
      } else if (nowMs - connectStartMs >= STA_TIMEOUT_MS) {
        logPrintf("STA timeout -> fallback SoftAP");
        WiFi.disconnect(true);
        startSoftAp();
      }
      return;
    }

    if (servicesStarted) {
      server.handleClient();
      ArduinoOTA.handle();
    }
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
  const char* currentSsid() const { return activeSsid.c_str(); }
  const char* currentIp() const { return ipStr.c_str(); }
  const char* mdnsHost() const { return hostname.c_str(); }

  bool consumeDirty() {
    bool d = stateDirty;
    stateDirty = false;
    return d;
  }

private:
  MidiRouter& router;
  WebServer server{80};

  State state = State::Off;
  bool servicesStarted = false;
  bool stateDirty = false;
  bool usbConnected = false;
  bool dawActive = false;

  bool otaActive = false;
  uint8_t otaPercent = 0;

  uint32_t connectStartMs = 0;
  uint32_t pendingStopMs = 0;
  uint32_t pendingReconnectMs = 0;
  uint32_t pendingRebootMs = 0;

  String staSsid;
  String staPass;
  String hostname = "keycompanion";
  String activeSsid;
  String ipStr = "0.0.0.0";

  void loadConfig() {
    Preferences prefs;
    if (!prefs.begin("keycomp", true)) return;
    staSsid = prefs.getString("ssid", "");
    staPass = prefs.getString("pass", "");
    hostname = prefs.getString("host", "keycompanion");
    if (hostname.length() == 0) hostname = "keycompanion";
    prefs.end();
  }

  void saveWifiConfig(const String& newSsid, const String& newPass, const String& newHost) {
    Preferences prefs;
    if (!prefs.begin("keycomp", false)) return;
    bool changedSsid = (newSsid != staSsid);
    prefs.putString("ssid", newSsid);
    if (newPass.length() > 0 || changedSsid) {
      prefs.putString("pass", newPass);
      staPass = newPass;
    }
    String h = newHost.length() > 0 ? newHost : String("keycompanion");
    prefs.putString("host", h);
    prefs.end();
    staSsid = newSsid;
    hostname = h;
    logPrintf("Wi-Fi config saved (SSID:%s host:%s)", staSsid.c_str(), hostname.c_str());
  }

  void startSoftAp() {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    state = State::RunningAp;
    activeSsid = AP_SSID;
    ipStr = WiFi.softAPIP().toString();
    startServices();
    logPrintf("SoftAP up: %s (%s)", AP_SSID, ipStr.c_str());
    stateDirty = true;
  }

  void startServices() {
    if (servicesStarted) return;

    if (MDNS.begin(hostname.c_str())) {
      MDNS.addService("http", "tcp", 80);
    } else {
      logPrintf("mDNS start failed");
    }

    setupArduinoOta();
    setupWebServer();
    remoteLog.setNetworkActive(true);
    servicesStarted = true;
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

  void setupWebServer() {
    const char* hdrs[] = {"Content-Length"};
    server.collectHeaders(hdrs, 1);

    server.on("/", HTTP_GET, [this]() {
      server.send_P(200, "text/html", INDEX_HTML);
    });

    server.on("/api/status", HTTP_GET, [this]() {
      String j;
      j.reserve(256);
      j += "{\"mode\":\"";
      j += modeLabel();
      j += "\",\"ssid\":\"";
      j += staSsid;
      j += "\",\"ip\":\"";
      j += ipStr;
      j += "\",\"host\":\"";
      j += hostname;
      j += "\",\"usb\":";
      j += usbConnected ? "true" : "false";
      j += ",\"daw\":";
      j += dawActive ? "true" : "false";
      j += ",\"routes\":[";
      for (uint8_t ch = 1; ch <= 16; ++ch) {
        if (ch > 1) j += ',';
        j += String(static_cast<uint8_t>(router.route(ch)));
      }
      j += "]}";
      server.send(200, "application/json", j);
    });

    server.on("/api/routes", HTTP_POST, [this]() {
      if (!server.hasArg("r")) {
        server.send(400, "text/plain", "Missing r");
        return;
      }
      String rStr = server.arg("r");
      int start = 0;
      for (uint8_t ch = 1; ch <= 16; ++ch) {
        int comma = rStr.indexOf(',', start);
        String tok = (comma < 0) ? rStr.substring(start) : rStr.substring(start, comma);
        int val = tok.toInt();
        if (val >= 0 && val <= 3) {
          router.setRoute(ch, static_cast<BusRoute>(val), false);
        }
        if (comma < 0) break;
        start = comma + 1;
      }
      router.saveRoutes();
      stateDirty = true;
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/wifi", HTTP_POST, [this]() {
      String newSsid = server.arg("ssid");
      String newPass = server.arg("pass");
      String newHost = server.arg("host");
      saveWifiConfig(newSsid, newPass, newHost);
      server.send(200, "text/plain", "Reconnecting");
      pendingReconnectMs = millis() + 400;
    });

    server.on("/api/wifi/off", HTTP_POST, [this]() {
      server.send(200, "text/plain", "Disabling Wi-Fi");
      pendingStopMs = millis() + 300;
    });

    server.on("/api/logs", HTTP_GET, [this]() {
      String out;
      remoteLog.dumpTo(out);
      server.send(200, "text/plain", out);
    });

    server.on("/api/logs/clear", HTTP_POST, [this]() {
      remoteLog.clear();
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

    server.begin();
  }

  size_t otaExpectedBytes = 0;
};
