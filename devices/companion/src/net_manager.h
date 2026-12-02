#pragma once
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <ESPmDNS.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include <microcell/log.h>
#include <microcell/scales.h>
#include <microcell/storage.h>
#include "midi_router.h"
#include "sequencer.h"

static const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>KeyCompanion v2 Config</title>
<style>
  :root{--bg:#0f1217;--card:#181d25;--bd:#2a3240;--fg:#e5ebf4;--mut:#8b97ab;--acc:#38bdf8;--ok:#22c55e;--err:#ef4444;}
  *{box-sizing:border-box}
  body{margin:0;padding:14px;font:13.5px/1.45 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--fg);max-width:920px;margin:0 auto}
  h1{font-size:1.25rem;margin:0 0 12px;display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap}
  h2{font-size:.98rem;margin:0 0 10px;color:var(--acc)}
  .pill{font-size:.75rem;padding:3px 9px;border-radius:99px;background:#1f2937;color:var(--ok);border:1px solid var(--bd)}
  .card{background:var(--card);border:1px solid var(--bd);border-radius:10px;padding:13px;margin-bottom:13px}
  table{width:100%;border-collapse:collapse;font-size:.86rem}
  th,td{padding:5px 6px;border-bottom:1px solid #222936;text-align:left}
  th{color:var(--mut);font-weight:600}
  label{font-size:.8rem;color:var(--mut);display:block;margin-bottom:3px}
  select,input[type=text],input[type=password],input[type=number],input[type=file]{background:#0d1016;color:var(--fg);border:1px solid var(--bd);border-radius:6px;padding:5px 7px;font:inherit}
  input[type=number]{width:68px}
  .row{display:flex;flex-wrap:wrap;gap:10px;align-items:end;margin-bottom:8px}
  .row>div{flex:1;min-width:120px}
  .row input[type=text],.row input[type=password],.row select{width:100%}
  .chk{display:flex;align-items:center;gap:6px;font-size:.85rem;color:var(--fg)}
  button{background:var(--acc);color:#06121c;font-weight:700;border:0;border-radius:7px;padding:7px 13px;cursor:pointer;font:inherit}
  button.sec{background:#252d3b;color:var(--fg)}
  button.danger{background:var(--err);color:#fff}
  button:disabled{opacity:.5;cursor:default}
  pre{background:#090b10;border:1px solid var(--bd);border-radius:7px;padding:10px;height:190px;overflow:auto;margin:0;font:12px/1.4 ui-monospace,SFMono-Regular,Menlo,monospace;color:#b8f3c6}
  .bar{height:10px;background:#0d1016;border:1px solid var(--bd);border-radius:6px;overflow:hidden;margin-top:8px}
  .bar>div{height:100%;width:0%;background:var(--ok);transition:width .15s}
  .msg{font-size:.82rem;color:var(--mut);margin-left:8px}
</style>
</head>
<body>
<h1><span>AtomS3R KeyCompanion v2</span><span id="status" class="pill">Loading...</span></h1>

<div class="card">
  <h2 style="display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap">
    <span>1. 8-Track Suitcase Routing Matrix</span>
    <span style="display:flex;align-items:center;gap:6px;font-weight:400">
      <button id="playBtn" class="sec" style="padding:4px 10px;font-size:.8rem" onclick="togglePlay()">Play</button>
      <input id="bpmIn" type="number" min="40" max="240" value="120" style="width:62px;padding:3px 6px">
      <button class="sec" style="padding:4px 9px;font-size:.8rem" onclick="setBpm()">BPM</button>
    </span>
  </h2>
  <table>
    <thead><tr><th>Track</th><th>Bus</th><th>MIDI Ch</th><th>Transpose</th><th>Scale Lock</th><th>Pattern</th></tr></thead>
    <tbody id="tracks"></tbody>
  </table>
  <div style="margin-top:10px">
    <button onclick="saveTracks()">Save Tracks to NVS</button>
    <span id="trkMsg" class="msg"></span>
  </div>
</div>

<div class="card">
  <h2>2. Live Keyboard Transposition &amp; Scale Engine</h2>
  <div class="row">
    <div><label>Root Key (MIDI Note)</label><input id="trRoot" type="number" min="24" max="72" value="48"></div>
    <div><label>Scale</label><select id="trScale">
      <option value="0">Chromatic</option><option value="1">Major</option>
      <option value="2">Nat Minor</option><option value="3">Dorian</option>
      <option value="4">Mixolydian</option><option value="5">Pentatonic</option>
    </select></div>
    <div><label>Quantize Boundary</label><select id="trQuant">
      <option value="0">Immediate</option><option value="1">Beat (24t)</option><option value="2">Bar (96t)</option>
    </select></div>
    <div style="flex:0;min-width:150px">
      <label class="chk"><input id="trLock" type="checkbox"> Scale-Locked</label>
      <label class="chk"><input id="trBass" type="checkbox"> Bass-Follow Split</label>
    </div>
  </div>
  <button onclick="saveTranspose()">Save Transpose Rules</button>
  <span id="trMsg" class="msg"></span>
</div>

<div class="card">
  <h2>3. Zoom LiveTrak L6max CC Map (Bus B)</h2>
  <div class="row">
    <div><label>MIDI Ch</label><input id="l6Ch" type="number" min="1" max="16"></div>
    <div><label>Level Base</label><input id="l6Lvl" type="number" min="0" max="119"></div>
    <div><label>Mute Base</label><input id="l6Mut" type="number" min="0" max="119"></div>
    <div><label>Pan Base</label><input id="l6Pan" type="number" min="0" max="119"></div>
    <div><label>Hi EQ</label><input id="l6Hi" type="number" min="0" max="119"></div>
    <div><label>Mid EQ</label><input id="l6Mid" type="number" min="0" max="119"></div>
    <div><label>Lo EQ</label><input id="l6Lo" type="number" min="0" max="119"></div>
    <div><label>AUX 1</label><input id="l6A1" type="number" min="0" max="119"></div>
    <div><label>AUX 2</label><input id="l6A2" type="number" min="0" max="119"></div>
    <div><label>Trim/Comp</label><input id="l6Trm" type="number" min="0" max="119"></div>
  </div>
  <button onclick="saveL6()">Save L6max Map</button>
  <span id="l6Msg" class="msg"></span>
</div>

<div class="card">
  <h2>4. Wi-Fi &amp; mDNS Settings</h2>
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
    <span>5. Live Log Console (UDP :5555)</span>
    <button class="sec" style="padding:4px 10px;font-size:.8rem" onclick="clearLogs()">Clear</button>
  </h2>
  <pre id="logs"></pre>
</div>

<div class="card">
  <h2>6. Firmware Update (OTA .bin)</h2>
  <div class="row">
    <div><input id="fw" type="file" accept=".bin"></div>
    <div style="flex:0"><button id="upBtn" onclick="uploadFw()">Upload &amp; Flash</button></div>
  </div>
  <div class="bar"><div id="otaBar"></div></div>
  <div id="otaMsg" class="msg" style="margin:6px 0 0"></div>
</div>

<script>
const BUS_OPTS = [['0','Bus A (SAM)'],['1','Bus B (L6M)'],['2','Bus C (Ext)'],['3','Bus A+C']];

function buildTracks(list){
  const tb = document.getElementById('tracks');
  tb.innerHTML = '';
  list.forEach((t,i)=>{
    const tr = document.createElement('tr');
    const busSel = `<select id="tb${i}">${BUS_OPTS.map(([v,l])=>`<option value="${v}"${t.bus==v?' selected':''}>${l}</option>`).join('')}</select>`;
    tr.innerHTML = `<td><b>T${i+1}</b> ${t.lbl}</td><td>${busSel}</td>`+
      `<td><input id="tc${i}" type="number" min="1" max="16" value="${t.ch}"></td>`+
      `<td><input id="tf${i}" type="checkbox"${t.tr?' checked':''}></td>`+
      `<td><input id="ts${i}" type="checkbox"${t.sl?' checked':''}></td>`+
      `<td><button class="sec" style="padding:3px 8px;font-size:.78rem" onclick="clearTrack(${i})">Clear</button></td>`;
    tb.appendChild(tr);
  });
}

async function loadStatus(){
  try{
    const r = await fetch('/api/status');
    const s = await r.json();
    document.getElementById('status').textContent = `${s.mode} ${s.ip} | ${s.host}.local | ${s.bpm} BPM | USB:${s.usb?'OK':'WAIT'}`;
    document.getElementById('playBtn').textContent = s.play ? 'Stop' : 'Play';
    document.getElementById('bpmIn').value = s.bpm || 120;
    document.getElementById('ssid').value = s.ssid || '';
    document.getElementById('host').value = s.host || 'keycompanion';
    buildTracks(s.tracks || []);
    if(s.tr){
      document.getElementById('trRoot').value = s.tr.root;
      document.getElementById('trScale').value = s.tr.scale;
      document.getElementById('trQuant').value = s.tr.quant;
      document.getElementById('trLock').checked = s.tr.lock;
      document.getElementById('trBass').checked = s.tr.bass;
    }
    if(s.l6){
      const m = s.l6;
      document.getElementById('l6Ch').value = m[0]; document.getElementById('l6Lvl').value = m[1];
      document.getElementById('l6Mut').value = m[2]; document.getElementById('l6Pan').value = m[3];
      document.getElementById('l6Hi').value = m[4]; document.getElementById('l6Mid').value = m[5];
      document.getElementById('l6Lo').value = m[6]; document.getElementById('l6A1').value = m[7];
      document.getElementById('l6A2').value = m[8]; document.getElementById('l6Trm').value = m[9];
    }
  }catch(e){}
}

async function togglePlay(){
  const res = await fetch('/api/transport', {method:'POST', body:new URLSearchParams({play:'toggle'})});
  if(res.ok) loadStatus();
}

async function setBpm(){
  const bpm = document.getElementById('bpmIn').value;
  const res = await fetch('/api/transport', {method:'POST', body:new URLSearchParams({bpm})});
  if(res.ok) loadStatus();
}

async function clearTrack(i){
  const res = await fetch('/api/tracks/clear', {method:'POST', body:new URLSearchParams({i})});
  document.getElementById('trkMsg').textContent = res.ok ? `T${i+1} pattern cleared` : 'Error';
}

async function saveTracks(){
  const parts = [];
  for(let i=0;i<8;i++){
    const b = document.getElementById('tb'+i).value;
    const c = document.getElementById('tc'+i).value;
    const f = document.getElementById('tf'+i).checked ? 1 : 0;
    const s = document.getElementById('ts'+i).checked ? 1 : 0;
    parts.push(`${b}:${c}:${f}:${s}`);
  }
  const res = await fetch('/api/tracks', {method:'POST', body:new URLSearchParams({t:parts.join(',')})});
  document.getElementById('trkMsg').textContent = res.ok ? 'Saved!' : 'Error';
}

async function saveTranspose(){
  const body = new URLSearchParams({
    root: document.getElementById('trRoot').value,
    scale: document.getElementById('trScale').value,
    quant: document.getElementById('trQuant').value,
    lock: document.getElementById('trLock').checked ? '1' : '0',
    bass: document.getElementById('trBass').checked ? '1' : '0'
  });
  const res = await fetch('/api/transpose', {method:'POST', body});
  document.getElementById('trMsg').textContent = res.ok ? 'Saved!' : 'Error';
}

async function saveL6(){
  const ids = ['l6Ch','l6Lvl','l6Mut','l6Pan','l6Hi','l6Mid','l6Lo','l6A1','l6A2','l6Trm'];
  const vals = ids.map(id=>document.getElementById(id).value).join(',');
  const res = await fetch('/api/l6map', {method:'POST', body:new URLSearchParams({m:vals})});
  document.getElementById('l6Msg').textContent = res.ok ? 'Saved!' : 'Error';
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

  NetManager(MidiRouter& routerRef, Sequencer& seqRef, const mc::Storage& storeRef)
      : router(routerRef), seq(seqRef), store(storeRef) {}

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
      mc::logPrintf("Wi-Fi STA connecting: %s", staSsid.c_str());
    } else {
      startSoftAp();
    }
  }

  void stop() {
    if (state == State::Off) return;
    mc::logPrintf("Wi-Fi disabled (Perf mode)");
    mc::log.setNetworkActive(false);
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
        mc::logPrintf("Wi-Fi STA up: %s (%s.local)", ipStr.c_str(), hostname.c_str());
        stateDirty = true;
        ipPopupPending = true;
      } else if (nowMs - connectStartMs >= STA_TIMEOUT_MS) {
        mc::logPrintf("STA timeout -> fallback SoftAP");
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

private:
  MidiRouter& router;
  Sequencer& seq;
  const mc::Storage& store;
  WebServer server{80};

  State state = State::Off;
  bool servicesStarted = false;
  bool stateDirty = false;
  bool configChanged = false;
  bool ipPopupPending = false;
  bool usbConnected = false;
  bool dawActive = false;

  bool otaActive = false;
  uint8_t otaPercent = 0;
  size_t otaExpectedBytes = 0;

  uint32_t connectStartMs = 0;
  uint32_t pendingStopMs = 0;
  uint32_t pendingReconnectMs = 0;
  uint32_t pendingRebootMs = 0;

  String staSsid;
  String staPass;
  String hostname = "keycompanion";
  String activeSsid;
  String ipStr = "0.0.0.0";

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

  void loadConfig() {
    store.readSession([this](Preferences& prefs) {
      staSsid = prefs.getString("ssid", "");
      staPass = prefs.getString("pass", "");
      hostname = prefs.getString("host", "keycompanion");
      if (hostname.length() == 0) hostname = "keycompanion";
    });
  }

  void saveWifiConfig(const String& newSsid, const String& newPass, const String& newHost) {
    String h = newHost.length() > 0 ? newHost : String("keycompanion");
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
    mc::logPrintf("Wi-Fi config saved (SSID:%s host:%s)", staSsid.c_str(), hostname.c_str());
  }

  void startSoftAp() {
    WiFi.mode(WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASS);
    state = State::RunningAp;
    activeSsid = AP_SSID;
    ipStr = WiFi.softAPIP().toString();
    startServices();
    mc::logPrintf("SoftAP up: %s (%s)", AP_SSID, ipStr.c_str());
    stateDirty = true;
    ipPopupPending = true;
  }

  void startServices() {
    if (servicesStarted) return;
    if (MDNS.begin(hostname.c_str())) {
      MDNS.addService("http", "tcp", 80);
    } else {
      mc::logPrintf("mDNS start failed");
    }
    setupArduinoOta();
    setupWebServer();
    mc::log.setNetworkActive(true);
    servicesStarted = true;
  }

  void setupArduinoOta() {
    ArduinoOTA.setHostname(hostname.c_str());
    ArduinoOTA.onStart([this]() {
      otaActive = true;
      otaPercent = 0;
      stateDirty = true;
      mc::logPrintf("ArduinoOTA start");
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
      mc::logPrintf("ArduinoOTA complete, rebooting");
    });
    ArduinoOTA.onError([this](ota_error_t err) {
      otaActive = false;
      stateDirty = true;
      mc::logPrintf("ArduinoOTA error %u", static_cast<unsigned>(err));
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
      j.reserve(820);
      j += "{\"mode\":\""; j += modeLabel();
      j += "\",\"ssid\":\""; j += jsonEscape(staSsid);
      j += "\",\"ip\":\""; j += ipStr;
      j += "\",\"host\":\""; j += jsonEscape(hostname);
      j += "\",\"bpm\":"; j += String(seq.bpm());
      j += ",\"play\":"; j += seq.isPlaying() ? "true" : "false";
      j += ",\"usb\":"; j += usbConnected ? "true" : "false";
      j += ",\"daw\":"; j += dawActive ? "true" : "false";
      j += ",\"tracks\":[";
      for (uint8_t i = 0; i < 8; ++i) {
        const Track& t = seq.track(i);
        if (i > 0) j += ',';
        j += "{\"lbl\":\""; j += jsonEscape(String(t.label));
        j += "\",\"bus\":"; j += String(static_cast<uint8_t>(t.bus));
        j += ",\"ch\":"; j += String(t.midiCh);
        j += ",\"tr\":"; j += t.transposeFollow ? "true" : "false";
        j += ",\"sl\":"; j += t.scaleLock ? "true" : "false";
        j += '}';
      }
      const auto& tr = seq.transposer();
      j += "],\"tr\":{\"root\":"; j += String(tr.rootNote);
      j += ",\"scale\":"; j += String(static_cast<uint8_t>(tr.scale));
      j += ",\"quant\":"; j += String(static_cast<uint8_t>(tr.quantize));
      j += ",\"lock\":"; j += tr.scaleLocked ? "true" : "false";
      j += ",\"bass\":"; j += tr.bassFollowSplit ? "true" : "false";
      const auto& m = router.l6().ccMap();
      j += "},\"l6\":[";
      j += String(m.midiCh) + "," + String(m.levelBase) + "," + String(m.muteBase) + "," +
           String(m.panBase) + "," + String(m.hiEqBase) + "," + String(m.midEqBase) + "," +
           String(m.loEqBase) + "," + String(m.aux1Base) + "," + String(m.aux2Base) + "," +
           String(m.trimBase);
      j += "]}";
      server.send(200, "application/json", j);
    });

    server.on("/api/tracks", HTTP_POST, [this]() {
      String s = server.arg("t");
      int pos = 0;
      seq.withLock([&]() {
        for (uint8_t i = 0; i < 8; ++i) {
          int comma = s.indexOf(',', pos);
          String tok = (comma < 0) ? s.substring(pos) : s.substring(pos, comma);
          int c1 = tok.indexOf(':');
          int c2 = tok.indexOf(':', c1 + 1);
          int c3 = tok.indexOf(':', c2 + 1);
          if (c1 > 0 && c2 > c1 && c3 > c2) {
            Track& tr = seq.track(i);
            int b = tok.substring(0, c1).toInt();
            int ch = constrain(tok.substring(c1 + 1, c2).toInt(), 1, 16);
            int tf = tok.substring(c2 + 1, c3).toInt();
            int sl = tok.substring(c3 + 1).toInt();
            BusRoute newBus = (b >= 0 && b <= 3) ? static_cast<BusRoute>(b) : tr.bus;
            if (newBus != tr.bus || static_cast<uint8_t>(ch) != tr.midiCh) {
              seq.flushTrackNotes(i);
            }
            tr.bus = newBus;
            tr.midiCh = static_cast<uint8_t>(ch);
            tr.transposeFollow = (tf != 0);
            tr.scaleLock = (sl != 0);
          }
          if (comma < 0) break;
          pos = comma + 1;
        }
      });
      seq.saveTrackConfigs();
      configChanged = true;
      stateDirty = true;
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/transport", HTTP_POST, [this]() {
      if (server.hasArg("play") && server.arg("play") == "toggle") {
        seq.togglePlay();
      }
      if (server.hasArg("bpm")) {
        seq.setBpm(static_cast<uint16_t>(constrain(server.arg("bpm").toInt(), 40, 240)));
      }
      configChanged = true;
      stateDirty = true;
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/tracks/clear", HTTP_POST, [this]() {
      int idx = server.arg("i").toInt();
      if (idx >= 0 && idx < 8) {
        seq.clearTrackPattern(static_cast<uint8_t>(idx));
        configChanged = true;
        server.send(200, "text/plain", "OK");
      } else {
        server.send(400, "text/plain", "Bad track index");
      }
    });

    server.on("/api/transpose", HTTP_POST, [this]() {
      auto& tr = seq.transposer();
      tr.rootNote = constrain(server.arg("root").toInt(), 24, 72);
      int sc = server.arg("scale").toInt();
      if (sc >= 0 && sc < static_cast<int>(mc::ScaleType::Count)) tr.scale = static_cast<mc::ScaleType>(sc);
      int q = server.arg("quant").toInt();
      if (q >= 0 && q < static_cast<int>(mc::QuantizeMode::Count)) tr.quantize = static_cast<mc::QuantizeMode>(q);
      tr.scaleLocked = (server.arg("lock").toInt() != 0);
      tr.bassFollowSplit = (server.arg("bass").toInt() != 0);
      tr.save();
      mc::logPrintf("Transpose config saved (root:%d scale:%s)", tr.rootNote, mc::music::SCALE_NAMES[static_cast<uint8_t>(tr.scale)]);
      configChanged = true;
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/l6map", HTTP_POST, [this]() {
      String s = server.arg("m");
      int vals[10];
      int pos = 0;
      for (int i = 0; i < 10; ++i) {
        int comma = s.indexOf(',', pos);
        String tok = (comma < 0) ? s.substring(pos) : s.substring(pos, comma);
        vals[i] = tok.toInt();
        if (comma < 0) break;
        pos = comma + 1;
      }
      auto& m = router.l6().ccMap();
      m.midiCh    = constrain(vals[0], 1, 16);
      m.levelBase = constrain(vals[1], 0, 119);
      m.muteBase  = constrain(vals[2], 0, 119);
      m.panBase   = constrain(vals[3], 0, 119);
      m.hiEqBase  = constrain(vals[4], 0, 119);
      m.midEqBase = constrain(vals[5], 0, 119);
      m.loEqBase  = constrain(vals[6], 0, 119);
      m.aux1Base  = constrain(vals[7], 0, 119);
      m.aux2Base  = constrain(vals[8], 0, 119);
      m.trimBase  = constrain(vals[9], 0, 119);
      router.l6().saveMap();
      server.send(200, "text/plain", "OK");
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
      mc::log.dumpTo(out);
      server.send(200, "text/plain", out);
    });

    server.on("/api/logs/clear", HTTP_POST, [this]() {
      mc::log.clear();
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
          mc::logPrintf("Web OTA success, rebooting");
          pendingRebootMs = millis() + 500;
        } else {
          otaActive = false;
          stateDirty = true;
          mc::logPrintf("Web OTA error: %s", Update.errorString());
        }
      },
      [this]() {
        HTTPUpload& up = server.upload();
        if (up.status == UPLOAD_FILE_START) {
          otaActive = true;
          otaPercent = 0;
          otaExpectedBytes = static_cast<size_t>(server.header("Content-Length").toInt());
          stateDirty = true;
          mc::logPrintf("Web OTA start: %s", up.filename.c_str());
          if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
            mc::logPrintf("Update.begin failed: %s", Update.errorString());
          }
        } else if (up.status == UPLOAD_FILE_WRITE) {
          if (Update.write(up.buf, up.currentSize) != up.currentSize) {
            mc::logPrintf("Update.write failed: %s", Update.errorString());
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
            mc::logPrintf("Update.end failed: %s", Update.errorString());
          }
        } else if (up.status == UPLOAD_FILE_ABORTED) {
          Update.abort();
          otaActive = false;
          stateDirty = true;
          mc::logPrintf("Web OTA aborted");
        }
      });

    server.begin();
  }
};
