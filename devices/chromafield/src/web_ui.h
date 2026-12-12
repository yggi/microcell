#pragma once
#include <pgmspace.h>

static const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>ChromaField — Multichannel Auto-Space</title>
<style>
:root{--bg:#07090e;--p:#10141f;--p2:#171c2b;--b:#252e45;--t:#eef1f8;--m:#8490ab;--a:#6366f1;--a2:#38bdf8;--o:#f97316;--g:#10b981;--r:#ef4444}
*{box-sizing:border-box}
body{margin:0;font-family:-apple-system,BlinkMacSystemFont,"Segoe UI",Roboto,sans-serif;background:var(--bg);color:var(--t);line-height:1.35}
header{position:sticky;top:0;z-index:20;display:flex;flex-wrap:wrap;align-items:center;justify-content:space-between;gap:8px;padding:9px 14px;background:rgba(12,16,24,.92);backdrop-filter:blur(10px);border-bottom:1px solid var(--b)}
.brand{display:flex;align-items:center;gap:8px;font-weight:700;font-size:.95rem}
.dot{width:9px;height:9px;border-radius:50%;background:#39435c}.dot.ok{background:var(--g);box-shadow:0 0 9px var(--g)}
.wrap{max-width:1280px;margin:0 auto;padding:12px 14px 24px;display:flex;flex-direction:column;gap:11px}
.card{background:var(--p);border:1px solid var(--b);border-radius:10px;padding:11px 13px}
.row{display:flex;gap:7px;align-items:center}.row>*{flex:1}.row>.sh,.row>button{flex:0 0 auto}
input,select,button{font:inherit;font-size:.8rem;border-radius:6px;border:1px solid var(--b);background:var(--p2);color:var(--t);padding:5px 9px}
input[type=range]{padding:0;accent-color:var(--a);cursor:pointer}.perc input[type=range]{accent-color:var(--o)}
button{cursor:pointer;font-weight:500}button:hover{background:#21283d}
button.pri{background:var(--a);border-color:var(--a);color:#fff}
button.on{background:rgba(99,102,241,.28);border-color:var(--a);color:#e0e7ff}
button.on-g{background:rgba(16,185,129,.22);border-color:var(--g);color:#a7f3d0;font-weight:700}
button.on-o{background:rgba(249,115,22,.26);border-color:var(--o);color:#ffedd5}
button.learn{background:#f59e0b;border-color:#f59e0b;color:#111;font-weight:700}
.muted{color:var(--m);font-size:.75rem}
.stage{display:grid;grid-template-columns:220px 1fr;gap:12px;align-items:center}
@media(max-width:720px){.stage{grid-template-columns:1fr}}
#cv{width:210px;height:210px;max-width:100%;border-radius:8px;background:#040508;border:1px solid #20283d;display:block;margin:0 auto;image-rendering:pixelated}
.deck{display:grid;grid-template-columns:1fr 1fr 235px;gap:11px}
@media(max-width:960px){.deck{grid-template-columns:1fr 1fr}}
@media(max-width:640px){.deck{grid-template-columns:1fr}}
.shd{display:flex;justify-content:space-between;align-items:center;margin-bottom:7px;gap:6px}
.shd h2{margin:0;font-size:.74rem;text-transform:uppercase;letter-spacing:.06em;color:var(--m)}
.pad{position:relative;width:100%;aspect-ratio:1.25/1;border-radius:9px;border:1px solid var(--b);cursor:crosshair;user-select:none;touch-action:none;overflow:hidden}
.pad.fg{background:radial-gradient(circle at 12% 14%,rgba(56,189,248,.22),transparent 42%),radial-gradient(circle at 88% 86%,rgba(249,115,22,.22),transparent 42%),#090c14}
.pad.bg{background:radial-gradient(circle at 12% 14%,rgba(168,85,247,.2),transparent 42%),radial-gradient(circle at 88% 86%,rgba(249,115,22,.28),transparent 42%),#0b0a12}
.pad::before,.pad::after{content:"";position:absolute;background:rgba(255,255,255,.05);pointer-events:none}
.pad::before{left:50%;top:0;bottom:0;width:1px}.pad::after{top:50%;left:0;right:0;height:1px}
.anc{position:absolute;transform:translate(-50%,-50%);font-size:.62rem;font-weight:700;padding:2px 6px;border-radius:99px;background:rgba(10,13,22,.85);border:1px solid rgba(255,255,255,.16);color:#dbe4ff;cursor:pointer;white-space:nowrap;z-index:2}
.puck{position:absolute;width:16px;height:16px;border-radius:50%;background:#fff;border:3px solid var(--a);box-shadow:0 0 12px var(--a);transform:translate(-50%,-50%);pointer-events:none;z-index:5}
.puck.o{border-color:var(--o);box-shadow:0 0 12px var(--o)}
.ch-dot{position:absolute;width:20px;height:20px;border-radius:50%;transform:translate(-50%,-50%);display:flex;align-items:center;justify-content:center;font-size:.62rem;font-weight:800;color:#080a0f;border:2px solid #fff;box-shadow:0 0 10px currentColor;pointer-events:none;z-index:4;transition:left .18s linear,top .18s linear}
.scn{display:grid;grid-template-columns:repeat(6,1fr);gap:5px;margin-bottom:8px}
.scn button{padding:5px 0;font-weight:700;font-size:.74rem}
.scn button.act{background:var(--a);border-color:var(--a);color:#fff}
.dpad{display:grid;grid-template-columns:repeat(3,1fr);gap:5px;margin-top:8px}
.dpad button{padding:8px 4px;background:#231a16;border-color:#5a3827;color:#fed7aa;font-weight:700;font-size:.74rem}
details.drw{background:var(--p);border:1px solid var(--b);border-radius:10px;overflow:hidden}
details.drw>summary{list-style:none;cursor:pointer;display:flex;justify-content:space-between;align-items:center;padding:10px 13px;font-size:.8rem;font-weight:600;user-select:none}
details.drw>summary::-webkit-details-marker{display:none}
.db{padding:11px 13px;border-top:1px solid var(--b)}
.sgrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:7px}
.pbox{background:var(--p2);border:1px solid var(--b);border-radius:7px;padding:6px 8px}
.pbox .ph{display:flex;justify-content:space-between;font-size:.71rem;margin-bottom:4px}.pbox .v{font-family:monospace;color:#a5b4fc}
.perc .pbox .v{color:#fdba74}.pbox input{width:100%}
.fgrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(140px,1fr));gap:8px}
.fld label{display:block;font-size:.7rem;color:var(--m);margin-bottom:2px}.fld input,.fld select{width:100%}
.piano{display:flex;gap:2px;height:46px;user-select:none}
.key{flex:1;border-radius:0 0 5px 5px;border:1px solid rgba(255,255,255,.14);display:flex;justify-content:center;align-items:flex-end;padding-bottom:3px;font-size:.63rem;font-weight:700;cursor:pointer;color:#fff;text-shadow:0 1px 2px #000}
.key.sh{height:72%}
.mono{font-family:ui-monospace,Menlo,monospace;font-size:.72rem;color:var(--m)}
.prof{display:flex;flex-wrap:wrap;gap:10px;margin-top:6px;padding:6px 8px;background:#0a0d14;border:1px solid var(--b);border-radius:6px}
.ch-chip{display:flex;align-items:center;justify-content:space-between;gap:6px;padding:6px 8px;background:var(--p2);border:1px solid var(--b);border-radius:7px;font-size:.73rem}
.ch-badge{display:inline-block;padding:1px 6px;border-radius:99px;font-size:.68rem;font-weight:700;color:#080a0f}
</style>
</head>
<body>
<header>
  <div class="brand"><span id="wsDot" class="dot"></span><span>ChromaField ESP32</span><span class="muted">v3 • Multichannel</span></div>
  <div class="row sh" style="gap:6px;flex-wrap:wrap">
    <select id="wmSel" title="Browser WebMIDI Input -> ESP32"><option value="off">WebMIDI: Off</option></select>
    <button id="btnAuto" class="on-g" title="Auto-assign & orbit style points per MIDI channel">Auto-Ch: ON</button>
    <button id="btnBeat">Perc Beat</button>
    <button id="btnArp">3-Ch Jam</button>
    <button id="btnTest">Test Grid</button>
    <button id="btnClear">Clear</button>
    <button id="btnSave" class="pri">Save Flash</button>
  </div>
</header>

<div class="wrap">
  <section class="card stage">
    <canvas id="cv" width="1" height="1"></canvas>
    <div>
      <div class="row" style="margin-bottom:8px;flex-wrap:wrap">
        <div class="pbox"><div class="ph"><span>Brightness</span><span id="vBri" class="v">160</span></div><input id="sBri" type="range" min="10" max="255" value="160"/></div>
        <div class="pbox perc"><div class="ph"><span>BG Intensity</span><span id="vBgL" class="v">0.68</span></div><input id="sBgL" type="range" min="0" max="1" step="0.01" value="0.68"/></div>
        <div class="pbox perc"><div class="ph"><span>FG Gamma Pump</span><span id="vGamP" class="v">0.35</span></div><input id="sGamP" type="range" min="-0.6" max="0.8" step="0.02" value="0.35"/></div>
        <div class="pbox perc"><div class="ph"><span>FG Shock Push</span><span id="vShk" class="v">0.45</span></div><input id="sShk" type="range" min="0" max="1" step="0.01" value="0.45"/></div>
      </div>
      <div class="prof mono" id="profBar">
        <span id="stFps">FPS: --</span>
        <span id="stSim">Sim: -- µs</span>
        <span id="stLed">LED: -- µs</span>
        <span id="stMax">Max: -- µs</span>
        <span id="stHeap">Heap: -- KB</span>
        <span id="stMidi">MIDI U/USB/Web: 0/0/0</span>
      </div>
      <div class="row" style="margin-top:6px;justify-content:space-between;flex-wrap:wrap">
        <label class="muted" style="display:inline-flex;align-items:center;gap:5px;cursor:pointer;flex:0 0 auto">
          <input id="chkMirror" type="checkbox" checked/> Live <span id="dimLbl">--</span> Mirror (12 fps)
        </label>
        <span id="wmStat" class="mono">WebMIDI: ready</span>
      </div>
    </div>
  </section>

  <section class="deck">
    <div class="card">
      <div class="shd"><h2>Melodic Space (Channel Dots)</h2><div class="row sh"><button id="fgOrb" style="padding:2px 7px;font-size:.7rem">Orbit</button><span id="fgC" class="mono">0.42,0.74</span></div></div>
      <div id="fgPad" class="pad fg"><div id="fgChLayer"></div><div id="fgPuck" class="puck"></div></div>
    </div>
    <div class="card perc">
      <div class="shd"><h2>Percussive Background Space</h2><div class="row sh"><button id="bgOrb" style="padding:2px 7px;font-size:.7rem">Orbit</button><span id="bgC" class="mono">0.14,0.14</span></div></div>
      <div id="bgPad" class="pad bg"><div id="bgPuck" class="puck o"></div></div>
    </div>
    <div class="card" style="display:flex;flex-direction:column;justify-content:space-between">
      <div>
        <div class="shd"><h2>Snapshots (Shift+Click Save)</h2></div>
        <div id="scnGrid" class="scn"></div>
        <div class="muted" style="font-size:.72rem">In <strong>Auto-Ch</strong> mode, each MIDI channel learns its own style point (Bass→Scope, Pad→Flames, Arp→Raindrops, Ch10→Drums) &amp; blends the global field.</div>
      </div>
      <div class="dpad">
        <button id="dKick">Kick</button><button id="dSnare">Snare</button><button id="dHat">Hat</button>
      </div>
    </div>
  </section>

  <details class="drw" open>
    <summary><span>▶ Active MIDI Channels &amp; Learned Styles</span><span id="chCountBadge" class="muted">Auto-Mode Active</span></summary>
    <div class="db">
      <div id="chList" class="sgrid"><span class="muted">Play MIDI notes (or click 3-Ch Jam) to see live per-channel classification…</span></div>
    </div>
  </details>

  <details class="drw perc">
    <summary><span>▶ Percussion Space (14 Params, Trigger &amp; Groove)</span><span class="muted">Background + Cross-Mod</span></summary>
    <div class="db">
      <div class="fgrid" style="margin-bottom:9px">
        <div class="fld"><label>MIDI Percussion Source</label><select id="cPercSrc"><option value="0">Ch 10 + Low (&lt; C3)</option><option value="1">Ch 10 Only</option><option value="2">All Notes</option><option value="3">Disabled</option></select></div>
        <div class="fld"><label>Groove Pattern</label><select id="cPat"><option value="0">House 4/4</option><option value="1">Breakbeat</option><option value="2">Driving Techno</option><option value="3">Ambient</option></select></div>
        <div class="fld"><label>Groove BPM (<span id="vBpm">118</span>)</label><input id="cBpm" type="range" min="70" max="165" value="118"/></div>
      </div>
      <div id="bgSliders" class="sgrid"></div>
    </div>
  </details>

  <details class="drw">
    <summary><span>▶ Melodic Foreground Space (21 Physics Params)</span><span class="muted">Field + Wave</span></summary>
    <div class="db"><div id="fgSliders" class="sgrid"></div></div>
  </details>

  <details class="drw">
    <summary><span>▶ Matrix Layout, Color Order, GPIO Pins, CC Learn, Wi-Fi &amp; Firmware</span><span id="netBadge" class="muted">GPIO 13</span></summary>
    <div class="db">
      <div class="shd"><h2>Matrix Wiring &amp; Color Order (Instant)</h2></div>
      <div class="fgrid" style="margin-bottom:10px">
        <div class="fld"><label>Origin Corner</label><select id="cOrig"><option value="0">Top-Left</option><option value="1">Bottom-Left</option><option value="2">Top-Right</option><option value="3">Bottom-Right</option></select></div>
        <div class="fld"><label>Scan Axis</label><select id="cAxis"><option value="0">Horizontal Rows</option><option value="1">Vertical Columns</option></select></div>
        <div class="fld"><label>Serpentine Wiring</label><select id="cSerp"><option value="1">Yes (Zig-Zag)</option><option value="0">No (Progressive)</option></select></div>
        <div class="fld"><label>LED Color Order</label><select id="cOrd"><option value="0">GRB (WS2812B Std)</option><option value="1">RGB</option><option value="2">BRG</option><option value="3">RBG</option><option value="4">GBR</option><option value="5">BGR</option></select></div>
        <div class="fld"><label>Base Gamma (<span id="vGam">1.5</span>)</label><input id="cGam" type="range" min="1.0" max="2.4" step="0.1" value="1.5"/></div>
        <div class="fld"><label>Default Octave (100% Sat)</label><select id="cOct"><option value="2">C2</option><option value="3">C3</option><option value="4" selected>C4</option><option value="5">C5</option></select></div>
        <div class="fld"><label>Keyboard Span (Manual Mode)</label><select id="cSpan"><option value="36,84">49-Key (C2–C6)</option><option value="36,96" selected>61-Key (C2–C7)</option><option value="21,108">88-Key (A0–C8)</option></select></div>
      </div>

      <div class="shd"><h2>Hardware GPIO Pins (Saves to Flash &amp; Reboots)</h2></div>
      <div class="fgrid" style="margin-bottom:10px;align-items:end">
        <div class="fld"><label>LED Data GPIO</label><input id="pLed" type="number" min="1" max="48" value="13"/></div>
        <div class="fld"><label>MIDI UART RX GPIO</label><input id="pRx" type="number" min="1" max="48" value="11"/></div>
        <div class="fld"><label>MIDI UART TX GPIO</label><input id="pTx" type="number" min="0" max="48" value="12"/></div>
        <button id="btnPins" class="pri">Save Pins &amp; Reboot</button>
      </div>

      <div class="shd"><h2>MIDI Control (config port, or a management channel on the main port &amp; DIN)</h2></div>
      <div class="row">
        <div class="fld"><label>Management Channel</label><select id="cMgmt"></select></div>
        <div class="fld"><label>Program Change on Any Channel (legacy)</label><select id="cPcAny"><option value="1">On</option><option value="0">Off</option></select></div>
      </div>

      <div class="shd"><h2>MIDI CC Learn (Works with UART, USB &amp; WebMIDI)</h2></div>
      <div id="ccGrid" class="sgrid" style="margin-bottom:10px"></div>

      <div class="shd"><h2>Wi-Fi Credentials (Saves &amp; Reboots)</h2></div>
      <div class="row">
        <input id="wSsid" placeholder="Wi-Fi SSID"/><input id="wPass" type="password" placeholder="Password"/>
        <button id="btnWifi" class="pri">Save Wi-Fi &amp; Reboot</button>
      </div>

      <div class="shd" style="margin-top:10px"><h2>Firmware Update (OTA .bin)</h2></div>
      <div class="row">
        <input id="fw" type="file" accept=".bin"/>
        <button id="upBtn" class="pri">Upload &amp; Flash</button>
      </div>
      <div style="height:8px;background:#0d1016;border:1px solid var(--b);border-radius:6px;overflow:hidden;margin-top:8px"><div id="otaBar" style="height:100%;width:0%;background:var(--g);transition:width .15s"></div></div>
      <div id="otaMsg" class="muted" style="margin-top:5px"></div>
    </div>
  </details>

  <section class="card" style="padding:8px 12px">
    <div class="shd" style="margin-bottom:5px"><h2>Test Keyboard (C = Red)</h2><span class="muted">Sends on Ch 1</span></div>
    <div id="piano" class="piano"></div>
  </section>
</div>

<script>
(()=>{
const FG_A=[["Oscilloscope",.14,.14],["Spectrogram",.50,.12],["Waterfall Lin",.86,.14],["Harmonograph",.15,.50],["Circular Halo",.85,.50],["Raindrops",.14,.86],["Fireworks",.50,.88],["Flames",.86,.86]];
const BG_A=[["Velvet Breath",.14,.14],["Horizon Bars",.86,.14],["Liquid Pulse",.14,.86],["Strobe Matrix",.86,.86],["Aurora Drift",.50,.12],["Heartbeat",.14,.50],["Shockwave",.86,.50],["Prism Scatter",.50,.88]];
// Engine sliders come from the device's manifest (controls.h), in each engine's parameter order.
let FG_P=[],BG_P=[];
const sliderList=(m,eng)=>m.controls.filter(c=>c.scope===eng&&c.group==="Physics").map(c=>[c.label,c.lo,c.hi,+((c.hi-c.lo)/100).toPrecision(2)]);
const CC_L=["FG Morph X","FG Morph Y","BG Morph X","BG Morph Y","BG Intensity","FG Gamma Pump","FG Shock Push","Harmonic Glow"];
const CH_COLS=["#38bdf8","#fb923c","#34d399","#c084fc","#f472b6","#facc15","#22d3ee","#a3e635","#fb7185","#f97316","#60a5fa","#e879f9","#4ade80","#fbbf24","#818cf8","#2dd4bf"];

let ws,st=null,lastSend=0,wmSelected="all";
const cv=document.getElementById("cv"),ctx=cv.getContext("2d");
let img=null,mw=0,mh=0;
function setDims(w,h){
  if(w===mw&&h===mh)return;
  mw=w;mh=h;cv.width=w;cv.height=h;img=ctx.createImageData(w,h);
  // Longest side 210px; a strip stays visible as a bar at least 14px tall
  const s=210/Math.max(w,h);cv.style.width=Math.max(14,w*s)+"px";cv.style.height=Math.max(14,h*s)+"px";
  el("dimLbl").textContent=h===1?`${w}-LED strip`:`${w}×${h}`;
}
const el=id=>document.getElementById(id);

function send(o){if(ws&&ws.readyState===1)ws.send(JSON.stringify(o));}
function sendThrot(o){const n=performance.now();if(n-lastSend>28){lastSend=n;send(o);}}

const wmBuf=new Uint8Array(4);wmBuf[0]=0xFE;
function sendRawMidi(data){
  if(!ws||ws.readyState!==1||data.length<2)return;
  const s=data[0];if(s>=0xF8)return;
  wmBuf[1]=s;wmBuf[2]=data[1]||0;wmBuf[3]=data[2]||0;
  ws.send(wmBuf.buffer);
}

function initWebMidi(){
  if(!navigator.requestMIDIAccess){el("wmStat").textContent="WebMIDI: unsupported browser";return;}
  navigator.requestMIDIAccess({sysex:false}).then(acc=>{
    const bind=()=>{
      const sel=el("wmSel"),prev=sel.value;
      sel.innerHTML='<option value="all">WebMIDI: All Inputs</option><option value="off">WebMIDI: Off</option>';
      let n=0;
      for(const inp of acc.inputs.values()){
        n++;
        const o=document.createElement("option");o.value=inp.id;o.textContent="WebMIDI: "+(inp.name||inp.id);sel.appendChild(o);
        inp.onmidimessage=e=>{if(wmSelected==="all"||wmSelected===inp.id)sendRawMidi(e.data);};
      }
      if([...sel.options].some(o=>o.value===prev))sel.value=prev; else sel.value="all";
      wmSelected=sel.value;
      el("wmStat").textContent=`WebMIDI: ${n} port(s) connected`;
    };
    bind();acc.onstatechange=bind;
  }).catch(err=>{el("wmStat").textContent="WebMIDI: "+err.message;});
}
el("wmSel").onchange=e=>{wmSelected=e.target.value;};

function renderChannels(chs,fgX,fgY){
  const layer=el("fgChLayer"),list=el("chList");
  layer.innerHTML="";
  if(fgX!==undefined){el("fgPuck").style.left=fgX*100+"%";el("fgPuck").style.top=fgY*100+"%";el("fgC").textContent=`${fgX.toFixed(2)},${fgY.toFixed(2)}`;}
  if(!chs||chs.length===0){
    list.innerHTML='<span class="muted">Play MIDI notes (or click 3-Ch Jam) to see live per-channel classification…</span>';
    el("chCountBadge").textContent="0 active";
    return;
  }
  el("chCountBadge").textContent=`${chs.length} active`;
  list.innerHTML="";
  chs.forEach(c=>{
    const col=CH_COLS[(c.ch-1)&15];
    if(c.r!=="Drums"){
      const d=document.createElement("div");d.className="ch-dot";
      d.style.left=c.x*100+"%";d.style.top=c.y*100+"%";d.style.background=col;d.style.color="#080a0f";
      d.textContent=c.ch;
      layer.appendChild(d);
    }
    const card=document.createElement("div");card.className="ch-chip";
    card.innerHTML=`<div><span class="ch-badge" style="background:${col}">Ch ${c.ch}</span> <strong>${c.r}</strong></div><div class="mono">G:${c.g}s P:${c.p}</div>`;
    list.appendChild(card);
  });
}

function connect(){
  ws=new WebSocket(`ws://${location.host}/ws`);
  ws.binaryType="arraybuffer";
  ws.onopen=()=>{el("wsDot").classList.add("ok");send({cmd:"getState"});send({cmd:"mirror",on:el("chkMirror").checked});};
  ws.onclose=()=>{el("wsDot").classList.remove("ok");setTimeout(connect,1500);};
  ws.onmessage=e=>{
    if(e.data instanceof ArrayBuffer){
      if(!img)return;
      const b=new Uint8Array(e.data),d=img.data;
      if(img&&b.length===mw*mh*3){for(let i=0,j=0;i<b.length;i+=3,j+=4){d[j]=b[i];d[j+1]=b[i+1];d[j+2]=b[i+2];d[j+3]=255;}ctx.putImageData(img,0,0);}
      return;
    }
    const m=JSON.parse(e.data);
    if(m.type==="state"){st=m;if(m.cfg&&m.cfg.w)setDims(m.cfg.w,m.cfg.h);syncUI();}
    else if(m.type==="stat"){
      el("stFps").textContent=`FPS: ${m.fps}`;
      el("stSim").textContent=`Sim: ${m.simUs} µs`;
      el("stLed").textContent=`LED: ${m.ledUs} µs`;
      el("stMax").textContent=`Max: ${m.maxUs} µs`;
      el("stHeap").textContent=`Heap: ${m.heap} KB`;
      el("stMidi").textContent=`MIDI U/USB/Web: ${m.uart}/${m.usbEn?m.usb:"-"}/${m.web} (drop:${m.drop})`;
      el("netBadge").textContent=`GPIO ${m.ledPin} • ${m.ip}`;
      renderChannels(m.chs, m.fgX, m.fgY);
    }
  };
}

function buildPad(padId,puckId,cId,orbId,anchors,sp){
  const pad=el(padId),puck=el(puckId);
  anchors.forEach((a,i)=>{
    const d=document.createElement("div");d.className="anc";d.style.left=a[1]*100+"%";d.style.top=a[2]*100+"%";d.textContent=a[0];
    d.onpointerdown=ev=>{ev.stopPropagation();send({cmd:"attr",sp,idx:i});puck.style.left=a[1]*100+"%";puck.style.top=a[2]*100+"%";};
    pad.appendChild(d);
  });
  let drag=false;
  const upd=ev=>{
    const r=pad.getBoundingClientRect(),x=Math.max(0,Math.min(1,(ev.clientX-r.left)/r.width)),y=Math.max(0,Math.min(1,(ev.clientY-r.top)/r.height));
    puck.style.left=x*100+"%";puck.style.top=y*100+"%";el(cId).textContent=`${x.toFixed(2)},${y.toFixed(2)}`;
    sendThrot({cmd:"morph",sp,x,y});
  };
  pad.onpointerdown=ev=>{drag=true;pad.setPointerCapture(ev.pointerId);upd(ev);};
  pad.onpointermove=ev=>{if(drag)upd(ev);};
  pad.onpointerup=()=>{drag=false;};
  el(orbId).onclick=()=>send({cmd:"orbit",sp});
}

function buildSliders(cid,list,sp){
  const c=el(cid);c.innerHTML="";
  list.forEach((p,idx)=>{
    const d=document.createElement("div");d.className="pbox";
    d.innerHTML=`<div class="ph"><span>${p[0]}</span><span class="v" id="v_${sp}_${idx}">0</span></div><input id="s_${sp}_${idx}" type="range" min="${p[1]}" max="${p[2]}" step="${p[3]}"/>`;
    d.querySelector("input").oninput=e=>{const v=+e.target.value;el(`v_${sp}_${idx}`).textContent=v.toFixed(2);sendThrot({cmd:"param",sp,idx,v});};
    c.appendChild(d);
  });
}

function syncUI(){
  if(!st)return;
  el("fgPuck").style.left=st.fgX*100+"%";el("fgPuck").style.top=st.fgY*100+"%";el("fgC").textContent=`${st.fgX.toFixed(2)},${st.fgY.toFixed(2)}`;
  el("bgPuck").style.left=st.bgX*100+"%";el("bgPuck").style.top=st.bgY*100+"%";el("bgC").textContent=`${st.bgX.toFixed(2)},${st.bgY.toFixed(2)}`;
  el("btnAuto").className=st.auto?"on-g":"";
  el("btnAuto").textContent=st.auto?"Auto-Ch: ON":"Auto-Ch: Manual";
  el("fgOrb").classList.toggle("on",!!st.fgOrb);el("bgOrb").classList.toggle("on-o",!!st.bgOrb);
  el("btnArp").classList.toggle("on",!!st.arp);el("btnBeat").classList.toggle("on-o",!!st.beat);
  el("btnTest").classList.toggle("on",!!st.test);
  st.fgP.forEach((v,i)=>{const s=el(`s_fg_${i}`);if(s){s.value=v;el(`v_fg_${i}`).textContent=v.toFixed(2);}});
  st.bgP.forEach((v,i)=>{const s=el(`s_bg_${i}`);if(s){s.value=v;el(`v_bg_${i}`).textContent=v.toFixed(2);}});
  el("sBri").value=st.cfg.bri;el("vBri").textContent=st.cfg.bri;
  el("sBgL").value=st.bgP[0];el("vBgL").textContent=st.bgP[0].toFixed(2);
  el("sGamP").value=st.bgP[10];el("vGamP").textContent=st.bgP[10].toFixed(2);
  el("sShk").value=st.bgP[12];el("vShk").textContent=st.bgP[12].toFixed(2);
  el("cOrig").value=st.cfg.orig;el("cAxis").value=st.cfg.vert?1:0;el("cSerp").value=st.cfg.serp?1:0;
  el("cOrd").value=st.cfg.ord;
  el("cGam").value=st.cfg.gam;el("vGam").textContent=st.cfg.gam.toFixed(1);
  el("cOct").value=st.cfg.oct;el("cSpan").value=`${st.cfg.lo},${st.cfg.hi}`;
  el("cPercSrc").value=st.cfg.psrc;el("cPat").value=st.cfg.pat;el("cBpm").value=st.cfg.bpm;el("vBpm").textContent=st.cfg.bpm;
  el("cMgmt").value=st.mgmt;el("cPcAny").value=st.pcAny?1:0;
  el("pLed").value=st.cfg.pLed;el("pRx").value=st.cfg.pRx;el("pTx").value=st.cfg.pTx;
  const sg=el("scnGrid");sg.innerHTML="";
  for(let i=0;i<6;i++){const b=document.createElement("button");b.textContent=i+1;if(st.scn===i)b.className="act";b.onclick=e=>send({cmd:e.shiftKey?"saveScene":"scene",idx:i});sg.appendChild(b);}
  const cg=el("ccGrid");cg.innerHTML="";
  st.cc.forEach((cc,i)=>{
    const d=document.createElement("div");d.className="pbox";
    d.innerHTML=`<div class="ph"><span>${CC_L[i]}</span><span class="v">CC ${cc}</span></div><button style="width:100%;padding:3px" class="${st.learn===i?'learn':''}">${st.learn===i?'Twist Knob...':'MIDI Learn'}</button>`;
    d.querySelector("button").onclick=()=>send({cmd:"ccLearn",slot:st.learn===i?-1:i});
    cg.appendChild(d);
  });
}

function buildPiano(){
  const p=el("piano"),nm=["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"];
  for(let i=0;i<16;i++){
    const n=60+i,s=n%12,k=document.createElement("div");
    k.className="key"+([1,3,6,8,10].includes(s)?" sh":"");
    k.style.background=`hsl(${s*30},100%,${i>=12?62:48}%)`;
    k.textContent=nm[s];
    k.onpointerdown=e=>{e.preventDefault();send({cmd:"note",n,v:115});};
    k.onpointerup=()=>send({cmd:"note",n,v:0});
    k.onpointerleave=()=>send({cmd:"note",n,v:0});
    p.appendChild(k);
  }
}

buildPad("fgPad","fgPuck","fgC","fgOrb",FG_A,"fg");
buildPad("bgPad","bgPuck","bgC","bgOrb",BG_A,"bg");
fetch("/api/manifest").then(r=>r.json()).then(m=>{
  FG_P=sliderList(m,"chroma_melody");BG_P=sliderList(m,"chroma_rhythm");
  buildSliders("fgSliders",FG_P,"fg");buildSliders("bgSliders",BG_P,"bg");
  const mg=m.controls.find(c=>c.id==="midi.management_channel");
  el("cMgmt").innerHTML=mg.options.map((o,i)=>`<option value="${i}">${i?"Ch "+o:"Off"}</option>`).join("");
  syncUI();
});
el("cMgmt").onchange=e=>send({cmd:"control",id:"midi.management_channel",v:+e.target.value});
el("cPcAny").onchange=e=>send({cmd:"control",id:"midi.pc_any_channel",v:+e.target.value});
buildPiano();
initWebMidi();

el("btnAuto").onclick=()=>send({cmd:"toggleAuto"});
el("btnBeat").onclick=()=>send({cmd:"toggleBeat"});
el("btnArp").onclick=()=>send({cmd:"toggleArp"});
el("btnTest").onclick=()=>send({cmd:"toggleTest"});
el("btnClear").onclick=()=>send({cmd:"clear"});
el("btnSave").onclick=()=>{send({cmd:"saveFlash"});el("btnSave").textContent="Saved!";setTimeout(()=>el("btnSave").textContent="Save Flash",1200);};
el("dKick").onpointerdown=()=>send({cmd:"perc",k:0});
el("dSnare").onpointerdown=()=>send({cmd:"perc",k:1});
el("dHat").onpointerdown=()=>send({cmd:"perc",k:2});
el("chkMirror").onchange=e=>send({cmd:"mirror",on:e.target.checked});

el("sBri").oninput=e=>{el("vBri").textContent=e.target.value;sendThrot({cmd:"cfg",bri:+e.target.value});};
el("sBgL").oninput=e=>{el("vBgL").textContent=(+e.target.value).toFixed(2);sendThrot({cmd:"param",sp:"bg",idx:0,v:+e.target.value});};
el("sGamP").oninput=e=>{el("vGamP").textContent=(+e.target.value).toFixed(2);sendThrot({cmd:"param",sp:"bg",idx:10,v:+e.target.value});};
el("sShk").oninput=e=>{el("vShk").textContent=(+e.target.value).toFixed(2);sendThrot({cmd:"param",sp:"bg",idx:12,v:+e.target.value});};

const sendCfg=()=>send({cmd:"cfg",orig:+el("cOrig").value,vert:el("cAxis").value==="1",serp:el("cSerp").value==="1",ord:+el("cOrd").value,gam:+el("cGam").value,oct:+el("cOct").value,lo:+el("cSpan").value.split(",")[0],hi:+el("cSpan").value.split(",")[1],psrc:+el("cPercSrc").value,pat:+el("cPat").value,bpm:+el("cBpm").value});
["cOrig","cAxis","cSerp","cOrd","cOct","cSpan","cPercSrc","cPat"].forEach(id=>el(id).onchange=sendCfg);
el("cGam").oninput=()=>{el("vGam").textContent=(+el("cGam").value).toFixed(1);sendThrot({cmd:"cfg",gam:+el("cGam").value});};
el("cBpm").oninput=()=>{el("vBpm").textContent=el("cBpm").value;sendThrot({cmd:"cfg",bpm:+el("cBpm").value});};
el("btnPins").onclick=()=>{if(confirm("Save new GPIO pins and reboot ESP32?"))send({cmd:"pins",led:+el("pLed").value,rx:+el("pRx").value,tx:+el("pTx").value});};
el("btnWifi").onclick=()=>send({cmd:"wifi",ssid:el("wSsid").value,pass:el("wPass").value});
el("upBtn").onclick=()=>{
  const f=el("fw").files[0];
  if(!f){el("otaMsg").textContent="Select a .bin file first.";return;}
  el("upBtn").disabled=true;
  const x=new XMLHttpRequest();
  x.open("POST","/update",true);
  x.upload.onprogress=e=>{if(e.lengthComputable){const p=Math.round(e.loaded*100/e.total);el("otaBar").style.width=p+"%";el("otaMsg").textContent=`Uploading ${p}%...`;}};
  x.onload=()=>{el("upBtn").disabled=false;el("otaMsg").textContent=x.status===200?"Flash OK! Rebooting...":("Flash failed: "+x.responseText);};
  x.onerror=()=>{el("upBtn").disabled=false;el("otaMsg").textContent="Upload error";};
  const fd=new FormData();fd.append("update",f,f.name);x.send(fd);
};

connect();
})();
</script>
</body>
</html>
)rawliteral";
