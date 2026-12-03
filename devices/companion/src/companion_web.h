#pragma once
#include <Arduino.h>
#include <WebServer.h>
#include <microcell/log.h>
#include <microcell/net_http_sync.h>
#include <microcell/net_shell.h>
#include <microcell/params.h>
#include <microcell/scales.h>
#include <esp_heap_caps.h>
#include "cells_bridge.h"
#include "gm_names.h"
#include "midi_router.h"
#include "sequencer.h"

static const char COMPANION_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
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
  input[type=range]{width:100%;accent-color:var(--acc)}
  .row{display:flex;flex-wrap:wrap;gap:10px;align-items:end;margin-bottom:8px}
  .row>div{flex:1;min-width:120px}
  .row input[type=text],.row input[type=password],.row select{width:100%}
  .pgrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(175px,1fr));gap:10px}
  .pbox{background:#11161e;border:1px solid #222936;border-radius:8px;padding:8px}
  .pbox .ptop{display:flex;justify-content:space-between;font-size:.78rem;color:var(--mut);margin-bottom:4px}
  .pbox .pval{color:var(--fg);font-weight:600}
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
  <h2 style="display:flex;justify-content:space-between;align-items:center;gap:8px;flex-wrap:wrap">
    <span>2. Cells Realized Loop Player</span>
    <span id="cellsBadge" class="pill" style="color:var(--mut)">Empty</span>
  </h2>
  <div id="cellsMeta" style="font-size:.85rem;color:var(--mut);margin-bottom:8px">No .cells piece loaded. Push via <code>cells-push</code> or upload a loop JSON below.</div>
  <div style="display:flex;flex-wrap:wrap;gap:7px;align-items:center;margin-bottom:8px">
    <button id="cellsMuteBtn" class="sec" onclick="cellsCtrl({mute:'toggle'})">Mute</button>
    <button id="cellsTrBtn" class="sec" onclick="cellsCtrl({transpose:'toggle'})">Transpose: ON</button>
    <button class="sec" onclick="cellsCtrl({action:'save'})">Save to Flash</button>
    <button class="danger" onclick="cellsClear()">Clear</button>
    <span id="cellsMsg" class="msg"></span>
  </div>
  <div class="row" style="margin-bottom:0">
    <div><input id="cellsFile" type="file" accept=".json,application/json"></div>
    <div style="flex:0"><button class="sec" onclick="uploadCellsJson()">Upload Loop JSON</button></div>
  </div>
</div>

<div class="card">
  <h2>3. Live Controls (microcell / cells Params)</h2>
  <div id="params" class="pgrid"></div>
</div>

<div class="card">
  <h2>3. Live Keyboard Transposition &amp; Scale Engine</h2>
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
  <h2>4. Zoom LiveTrak L6max CC Map (Bus B)</h2>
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
  <h2>5. Wi-Fi &amp; mDNS Settings</h2>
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
    <span>6. Live Log Console (UDP :5555)</span>
    <button class="sec" style="padding:4px 10px;font-size:.8rem" onclick="clearLogs()">Clear</button>
  </h2>
  <pre id="logs"></pre>
</div>

<div class="card">
  <h2>7. Firmware Update (OTA .bin)</h2>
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

async function setParam(id, val, lblEl){
  if(lblEl) lblEl.textContent = val;
  await fetch('/api/params', {method:'POST', body:new URLSearchParams({id, val})});
}

async function loadParams(){
  try{
    const r = await fetch('/api/params');
    const ps = await r.json();
    const grid = document.getElementById('params');
    grid.innerHTML = '';
    ps.forEach(p=>{
      const box = document.createElement('div');
      box.className = 'pbox';
      const top = document.createElement('div');
      top.className = 'ptop';
      const vSpan = document.createElement('span');
      vSpan.className = 'pval';
      vSpan.textContent = (p.type===2 && p.opts) ? (p.opts[p.val] || p.val) : (p.type===1 ? (p.val?'ON':'OFF') : p.val);
      top.innerHTML = `<span>${p.lbl}</span>`;
      top.appendChild(vSpan);
      box.appendChild(top);
      if(p.type === 2 && p.opts){
        const sel = document.createElement('select');
        sel.style.width = '100%';
        p.opts.forEach((o,idx)=>{
          const opt = document.createElement('option');
          opt.value = idx; opt.textContent = o;
          if(idx == p.val) opt.selected = true;
          sel.appendChild(opt);
        });
        sel.onchange = ()=>{ vSpan.textContent = p.opts[sel.value]; setParam(p.id, sel.value); };
        box.appendChild(sel);
      } else if(p.type === 1){
        const btn = document.createElement('button');
        btn.className = 'sec'; btn.style.width = '100%'; btn.style.padding = '4px';
        btn.textContent = p.val ? 'ON' : 'OFF';
        let cur = p.val ? 1 : 0;
        btn.onclick = ()=>{ cur = cur ? 0 : 1; btn.textContent = cur ? 'ON' : 'OFF'; vSpan.textContent = btn.textContent; setParam(p.id, cur); };
        box.appendChild(btn);
      } else {
        const rng = document.createElement('input');
        rng.type = 'range'; rng.min = p.min; rng.max = p.max; rng.value = p.val;
        rng.oninput = ()=> setParam(p.id, rng.value, vSpan);
        box.appendChild(rng);
      }
      grid.appendChild(box);
    });
  }catch(e){}
}

function renderCells(c){
  if(!c) return;
  const b = document.getElementById('cellsBadge');
  const m = document.getElementById('cellsMeta');
  const mb = document.getElementById('cellsMuteBtn');
  const tb = document.getElementById('cellsTrBtn');
  if(!c.loaded){
    b.textContent = 'Empty'; b.style.color = 'var(--mut)';
    m.innerHTML = 'No .cells piece loaded. Push via <code>cells-push</code> or upload a loop JSON below.';
    mb.textContent = 'Mute'; tb.textContent = 'Transpose: ' + (c.transpose ? 'ON' : 'OFF');
    return;
  }
  b.textContent = c.muted ? 'MUTED' : (c.swapPending ? 'SWAP...' : 'ACTIVE');
  b.style.color = c.muted ? 'var(--err)' : 'var(--ok)';
  m.textContent = `${c.name} | Bar ${c.bar+1}/${Math.max(1,c.bars)} (${c.loopTicks}t) | ${c.events}/${c.cap} ev | ${c.bpm} BPM | Flash: ${c.saved?'SAVED':'RAM'}`;
  mb.textContent = c.muted ? 'Unmute' : 'Mute';
  tb.textContent = 'Transpose: ' + (c.transpose ? 'ON' : 'OFF');
}

async function cellsCtrl(obj){
  const res = await fetch('/api/cells/control', {method:'POST', body:new URLSearchParams(obj)});
  document.getElementById('cellsMsg').textContent = res.ok ? await res.text() : 'Error';
  loadStatus(); loadParams();
}

async function cellsClear(){
  const res = await fetch('/api/cells/loop', {method:'DELETE'});
  document.getElementById('cellsMsg').textContent = res.ok ? 'Cleared' : 'Error';
  loadStatus(); loadParams();
}

async function uploadCellsJson(){
  const f = document.getElementById('cellsFile').files[0];
  if(!f){ document.getElementById('cellsMsg').textContent = 'Pick a .json file first.'; return; }
  const fd = new FormData();
  fd.append('loop', f, f.name);
  document.getElementById('cellsMsg').textContent = 'Uploading...';
  const res = await fetch('/api/cells/loop', {method:'POST', body:fd});
  const txt = await res.text();
  document.getElementById('cellsMsg').textContent = res.ok ? 'Loaded!' : ('Error: ' + txt);
  loadStatus(); loadParams();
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
    if(s.cells) renderCells(s.cells);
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
  if(res.ok){ loadStatus(); loadParams(); }
}

async function setBpm(){
  const bpm = document.getElementById('bpmIn').value;
  const res = await fetch('/api/transport', {method:'POST', body:new URLSearchParams({bpm})});
  if(res.ok){ loadStatus(); loadParams(); }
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
loadParams();
refreshLogs();
setInterval(refreshLogs, 1500);
</script>
</body>
</html>)HTML";

// Companion-specific Web UI & runtime parameter registration mounted onto reusable mc::NetShell.
class CompanionWeb {
public:
  static constexpr size_t MAX_CELLS_UPLOAD = 160 * 1024; // 160 KB in PSRAM (>4096 events JSON)

  CompanionWeb(MidiRouter& routerRef, Sequencer& seqRef,
               CellsBridge& cellsRef, mc::ParamRegistry& paramsRef)
      : router(routerRef), seq(seqRef), cells(cellsRef), params(paramsRef) {}

  void attachTo(mc::NetHttpSync& http) {
    registerParams();
    http.setCustomIndexHtml(COMPANION_HTML);
    http.setRouteMounter(&CompanionWeb::mountRoutesStatic, this);
  }

  void setUsbStatus(bool usbConn, bool dawAct) {
    usbConnected = usbConn;
    dawActive = dawAct;
  }

private:
  MidiRouter& router;
  Sequencer& seq;
  CellsBridge& cells;
  mc::ParamRegistry& params;
  volatile bool usbConnected = false;
  volatile bool dawActive = false;

  // Temporary PSRAM scratch buffer used only during multipart POST /api/cells/loop
  char*  uploadBuf      = nullptr;
  size_t uploadLen      = 0;
  bool   uploadUsed     = false;
  bool   uploadOverflow = false;

  void freeUploadBuf() {
    if (uploadBuf) {
      heap_caps_free(uploadBuf);
      uploadBuf = nullptr;
    }
    uploadLen = 0;
  }

  void registerParams() {
    params.addInt("clock.bpm", "Tempo BPM", "Clock", 40, 240, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->seq.bpm(); },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->seq.setBpm(static_cast<uint16_t>(v)); });

    params.addBool("clock.playing", "Transport Play", "Clock", this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->seq.isPlaying() ? 1 : 0; },
      [](void* c, int32_t v) {
        auto* self = static_cast<CompanionWeb*>(c);
        if (v) self->seq.start(); else self->seq.stop();
      });

    params.addInt("clock.swing", "Global Swing %", "Clock", 50, 75, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->seq.globalSwing(); },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->seq.setGlobalSwing(static_cast<uint8_t>(v)); });

    params.addInt("sam.master_vol", "SAM Master Vol", "SAM2695 FX", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().masterVol; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setMasterVolume(static_cast<uint8_t>(v)); });

    params.addEnum("sam.rev_type", "SAM Reverb Type", "SAM2695 FX", gm::REVERB_TYPES, 8, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().reverbType; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setReverbType(static_cast<uint8_t>(v)); });

    params.addInt("sam.rev_lvl", "SAM Reverb Level", "SAM2695 FX", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().reverbLevel; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setReverbLevel(static_cast<uint8_t>(v)); });

    params.addInt("sam.rev_time", "SAM Reverb Time", "SAM2695 FX", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().reverbTime; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setReverbTime(static_cast<uint8_t>(v)); });

    params.addEnum("sam.cho_type", "SAM Chorus Type", "SAM2695 FX", gm::CHORUS_TYPES, 8, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().chorusType; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setChorusType(static_cast<uint8_t>(v)); });

    params.addInt("sam.cho_lvl", "SAM Chorus Level", "SAM2695 FX", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().chorusLevel; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setChorusLevel(static_cast<uint8_t>(v)); });

    params.addInt("sam.cho_depth", "SAM Chorus Depth", "SAM2695 FX", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.sam().globals().chorusDepth; },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sam().setChorusDepth(static_cast<uint8_t>(v)); });

    params.addInt("circuit.mfilter", "Circuit Master Filter", "External", 0, 127, this,
      [](void* c) -> int32_t { return static_cast<CompanionWeb*>(c)->router.getCircuitMasterFilter(); },
      [](void* c, int32_t v) { static_cast<CompanionWeb*>(c)->router.sendCircuitMasterFilter(static_cast<uint8_t>(v)); });

    cells.registerParams();
  }

  static void mountRoutesStatic(WebServer& server, mc::NetShell& shell, void* ctx) {
    static_cast<CompanionWeb*>(ctx)->mountRoutes(server, shell);
  }

  void mountRoutes(WebServer& server, mc::NetShell& shell) {
    server.on("/api/status", HTTP_GET, [this, &server, &shell]() {
      String j;
      j.reserve(1024);
      j += "{\"mode\":\""; j += shell.modeLabel();
      j += "\",\"ssid\":\""; j += mc::NetShell::jsonEscape(String(shell.configuredSsid()));
      j += "\",\"ip\":\""; j += shell.currentIp();
      j += "\",\"host\":\""; j += mc::NetShell::jsonEscape(String(shell.mdnsHost()));
      j += "\",\"bpm\":"; j += String(seq.bpm());
      j += ",\"play\":"; j += seq.isPlaying() ? "true" : "false";
      j += ",\"usb\":"; j += usbConnected ? "true" : "false";
      j += ",\"daw\":"; j += dawActive ? "true" : "false";
      j += ",\"cells\":"; cells.appendStatusJson(j);
      j += ",\"tracks\":[";
      for (uint8_t i = 0; i < 8; ++i) {
        const Track& t = seq.track(i);
        if (i > 0) j += ',';
        j += "{\"lbl\":\""; j += mc::NetShell::jsonEscape(String(t.label));
        j += "\",\"bus\":"; j += String(static_cast<uint8_t>(t.bus));
        j += ",\"ch\":"; j += String(t.midiCh);
        j += ",\"prog\":"; j += String(t.program);
        j += ",\"len\":"; j += String(t.length);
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

    // --- Cells Realized Loop API ---
    server.on("/api/cells/status", HTTP_GET, [this, &server]() {
      String j;
      j.reserve(256);
      cells.appendStatusJson(j);
      server.send(200, "application/json", j);
    });

    server.on(
      "/api/cells/loop", HTTP_POST,
      [this, &server, &shell]() {
        CellsParseResult res;
        bool ok = false;
        if (uploadUsed) {
          if (uploadOverflow) {
            std::strncpy(res.error, "Payload exceeds 160KB limit", sizeof(res.error) - 1);
          } else if (uploadBuf && uploadLen > 0) {
            ok = cells.ingestLoopJson(uploadBuf, uploadLen, res);
          } else {
            std::strncpy(res.error, "Empty upload", sizeof(res.error) - 1);
          }
          freeUploadBuf();
          uploadUsed = false;
          uploadOverflow = false;
        } else {
          String body = server.arg("plain");
          ok = cells.ingestLoopJson(body.c_str(), body.length(), res);
        }

        if (ok) {
          shell.notifyConfigChanged();
          String resp;
          resp.reserve(280);
          resp += "{\"ok\":true,\"dropped\":"; resp += String(res.droppedEvents);
          resp += ",\"frees\":"; resp += String(static_cast<unsigned>(res.freeCount));
          resp += ",\"status\":"; cells.appendStatusJson(resp);
          resp += '}';
          server.send(200, "application/json", resp);
        } else {
          String err = "{\"ok\":false,\"err\":\"";
          mc::ParamRegistry::appendJsonEscaped(err, res.error);
          err += "\"}";
          server.send(400, "application/json", err);
        }
      },
      [this, &server]() {
        HTTPUpload& up = server.upload();
        if (up.status == UPLOAD_FILE_START) {
          freeUploadBuf();
          uploadUsed = true;
          uploadOverflow = false;
          uploadBuf = static_cast<char*>(heap_caps_malloc(MAX_CELLS_UPLOAD, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
          if (!uploadBuf) {
            uploadBuf = static_cast<char*>(heap_caps_malloc(64 * 1024, MALLOC_CAP_8BIT));
          }
        } else if (up.status == UPLOAD_FILE_WRITE) {
          if (!uploadBuf || uploadLen + up.currentSize > MAX_CELLS_UPLOAD) {
            uploadOverflow = true;
          } else {
            std::memcpy(uploadBuf + uploadLen, up.buf, up.currentSize);
            uploadLen += up.currentSize;
          }
        } else if (up.status == UPLOAD_FILE_ABORTED) {
          freeUploadBuf();
          uploadUsed = false;
          uploadOverflow = false;
        }
      });

    server.on("/api/cells/loop", HTTP_DELETE, [this, &server, &shell]() {
      cells.clearLoop();
      shell.notifyConfigChanged();
      server.send(200, "text/plain", "Cleared");
    });

    server.on("/api/cells/control", HTTP_POST, [this, &server, &shell]() {
      String msg = "OK";
      if (server.hasArg("mute")) {
        String m = server.arg("mute");
        if (m == "toggle") cells.loopPlayer().toggleMuted();
        else               cells.loopPlayer().setMuted(m == "1" || m == "true");
        msg = cells.loopPlayer().isMuted() ? "Muted" : "Active";
      }
      if (server.hasArg("transpose")) {
        String t = server.arg("transpose");
        if (t == "toggle") cells.loopPlayer().toggleTransposeFollow();
        else               cells.loopPlayer().setTransposeFollow(t == "1" || t == "true");
        msg = cells.loopPlayer().isTransposeFollow() ? "Transpose ON" : "Transpose OFF";
      }
      if (server.hasArg("action")) {
        String a = server.arg("action");
        if (a == "save") {
          bool ok = cells.saveToFlash();
          msg = ok ? "Saved to Flash" : "Save Failed";
        } else if (a == "load") {
          bool ok = cells.loadFromFlash();
          msg = ok ? "Loaded from Flash" : "No Saved Loop";
        } else if (a == "clear") {
          cells.clearLoop();
          msg = "Cleared";
        } else if (a == "delete_flash") {
          cells.deleteFlashSlot();
          msg = "Flash Slot Deleted";
        }
      }
      shell.notifyConfigChanged();
      server.send(200, "text/plain", msg);
    });

    server.on("/api/tracks", HTTP_POST, [this, &server, &shell]() {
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
      shell.notifyConfigChanged();
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/transport", HTTP_POST, [this, &server, &shell]() {
      if (server.hasArg("play") && server.arg("play") == "toggle") {
        seq.togglePlay();
      }
      if (server.hasArg("bpm")) {
        seq.setBpm(static_cast<uint16_t>(constrain(server.arg("bpm").toInt(), 40, 240)));
      }
      shell.notifyConfigChanged();
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/tracks/clear", HTTP_POST, [this, &server, &shell]() {
      int idx = server.arg("i").toInt();
      if (idx >= 0 && idx < 8) {
        seq.clearTrackPattern(static_cast<uint8_t>(idx));
        shell.notifyConfigChanged();
        server.send(200, "text/plain", "OK");
      } else {
        server.send(400, "text/plain", "Bad track index");
      }
    });

    server.on("/api/transpose", HTTP_POST, [this, &server, &shell]() {
      auto& tr = seq.transposer();
      tr.rootNote = constrain(server.arg("root").toInt(), 24, 72);
      int sc = server.arg("scale").toInt();
      if (sc >= 0 && sc < static_cast<int>(mc::ScaleType::Count)) tr.scale = static_cast<mc::ScaleType>(sc);
      int q = server.arg("quant").toInt();
      if (q >= 0 && q < static_cast<int>(mc::QuantizeMode::Count)) tr.quantize = static_cast<mc::QuantizeMode>(q);
      tr.scaleLocked = (server.arg("lock").toInt() != 0);
      tr.bassFollowSplit = (server.arg("bass").toInt() != 0);
      tr.save();
      mc::logPrintf("Transpose config saved (root:%d scale:%s)", tr.rootNote,
                    mc::music::SCALE_NAMES[static_cast<uint8_t>(tr.scale)]);
      shell.notifyConfigChanged();
      server.send(200, "text/plain", "OK");
    });

    server.on("/api/l6map", HTTP_POST, [this, &server]() {
      String s = server.arg("m");
      int vals[10] = {};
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
  }
};
