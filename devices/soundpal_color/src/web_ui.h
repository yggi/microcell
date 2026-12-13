#pragma once
// SoundPal Color's web page (http://soundpal.local): built in the browser from /api/manifest, so a
// control added to controls.h shows up here with nothing else to change. Adapted from ChipCell's:
// programs, snapshots, a keyboard and drum pads to audition, the battery, Wi-Fi and firmware update.
#include <Arduino.h>

namespace soundpal {

static const char WEB_UI_HTML[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>SoundPal Color</title><style>
body{font:14px system-ui,sans-serif;background:#111;color:#ddd;margin:0;padding:12px;max-width:980px}
h1{font-size:18px;margin:4px 0 12px}h2{font-size:15px;margin:0 0 8px;color:#9cf}h3{font-size:12px;margin:10px 0 4px;color:#888;text-transform:uppercase}
.card{background:#1b1b1b;border:1px solid #333;border-radius:8px;padding:10px;margin:0 0 12px}
.row{display:grid;grid-template-columns:150px 1fr 70px;gap:8px;align-items:center;margin:3px 0}
input[type=range]{width:100%}select,input,button{background:#222;color:#ddd;border:1px solid #444;border-radius:4px;padding:3px 6px}
button{cursor:pointer}button:hover{background:#333}.pads{display:flex;flex-wrap:wrap;gap:4px}.pads button{min-width:44px}
.v{font-variant-numeric:tabular-nums;color:#aaa;font-size:12px}.cols{display:grid;grid-template-columns:1fr 1fr;gap:12px}
@media(max-width:760px){.cols{grid-template-columns:1fr}}</style></head><body>
<h1>SoundPal Color <span class="v" id="bat"></span></h1>
<div class="card"><h2>Play</h2><h3>Melody</h3><div class="pads" id="keys"></div><h3>Rhythm</h3><div class="pads" id="hits"></div></div>
<div class="cols"><div id="melody"></div><div id="rhythm"></div></div>
<div id="device"></div>
<div class="card"><h2>Snapshots</h2><div class="pads" id="snaps"></div></div>
<div class="card"><h2>Wi-Fi</h2><input id="ssid" placeholder="SSID"> <input id="pass" type="password" placeholder="password">
<button onclick="post('/api/wifi',{ssid:ssid.value,pass:pass.value})">Join</button></div>
<div class="card"><h2>Firmware</h2><input id="fw" type="file" accept=".bin"> <button onclick="flash()">Upload &amp; flash</button> <span id="fwm"></span></div>
<script>
let M,V=[];const $=id=>document.getElementById(id);
const post=(u,b)=>fetch(u,{method:'POST',body:new URLSearchParams(b)});
const NAMES=['C','C#','D','D#','E','F','F#','G','G#','A','A#','B'];
const HITS=[[36,'Kick'],[38,'Snare'],[39,'Clap'],[42,'Hat'],[46,'Open hat'],[45,'Low tom'],[48,'High tom'],[49,'Crash'],
[60,'Laser'],[61,'Explosion'],[62,'Coin'],[63,'Jump'],[64,'Power-up'],[65,'Extra life'],[66,'Machine gun'],[67,'Alarm'],[68,'Hit'],[69,'Zap'],[70,'Teleport'],[71,'Game over']];
function fmt(c,v){if(c.type=='enum')return c.options[Math.round(v-c.lo)];if(c.type=='bool')return v>=.5?'on':'off';
 return (c.type=='float'?(+v).toFixed(Math.abs(c.hi-c.lo)>5?1:2):Math.round(v))+(c.unit?' '+c.unit:'')}
function widget(c,i){const r=document.createElement('div');r.className='row';const l=document.createElement('label');l.textContent=c.label;
 const out=document.createElement('span');out.className='v';let w;const send=v=>{V[i]=+v;out.textContent=fmt(c,v);
 if(c.reboot)return;post('/api/control',{id:c.id,v:v})};
 if(c.type=='enum'){w=document.createElement('select');c.options.forEach((o,k)=>{const e=document.createElement('option');e.value=c.lo+k;e.textContent=o;w.appendChild(e)});w.value=Math.round(V[i]);w.onchange=()=>send(w.value)}
 else if(c.type=='bool'){w=document.createElement('input');w.type='checkbox';w.checked=V[i]>=.5;w.onchange=()=>send(w.checked?1:0)}
 else if(c.type=='trigger'){w=document.createElement('button');w.textContent=c.label;w.onclick=()=>send(1)}
 else{w=document.createElement('input');w.type='range';w.min=c.lo;w.max=c.hi;w.step=c.type=='float'?(c.hi-c.lo)/400:1;w.value=V[i];w.oninput=()=>send(w.value)}
 w.dataset.i=i;out.textContent=c.type=='trigger'?'':fmt(c,V[i]);r.append(l,w,out);return r}
function card(title,scope,bank){const d=document.createElement('div');d.className='card';d.innerHTML='<h2>'+title+'</h2>';
 const e=M.engines.find(x=>x.id==scope);if(e){const p=document.createElement('div');p.className='pads';
  e.factory.forEach((n,k)=>{const b=document.createElement('button');b.textContent=n;b.onclick=()=>post('/api/program',{bank:e.bank,slot:k}).then(()=>setTimeout(load,120));p.appendChild(b)});d.appendChild(p)}
 let g='';M.controls.forEach((c,i)=>{if(c.scope!=scope||c.hidden)return;if(c.group!=g){g=c.group;const h=document.createElement('h3');h.textContent=g;d.appendChild(h)}d.appendChild(widget(c,i))});
 return d}
async function load(){M=M||await (await fetch('/api/manifest')).json();V=await (await fetch('/api/values')).json();
 for(const [id,t] of [['melody','Melody: chip_melody'],['rhythm','Rhythm: chip_rhythm'],['device','Device']]){const s=id=='device'?'device':'chip_'+id;$(id).replaceChildren(card(t,s))}}
function pads(){for(let n=48;n<=72;n++){const b=document.createElement('button');b.textContent=NAMES[n%12]+(Math.floor(n/12)-1);
 b.onpointerdown=()=>post('/api/note',{note:n,vel:110});b.onpointerup=b.onpointerleave=()=>post('/api/note',{note:n,vel:0});$('keys').appendChild(b)}
 HITS.forEach(([n,t])=>{const b=document.createElement('button');b.textContent=t;b.onpointerdown=()=>post('/api/hit',{note:n,vel:120});$('hits').appendChild(b)});
 for(let s=0;s<8;s++){const b=document.createElement('button');b.textContent='Recall '+(s+1);b.onclick=()=>post('/api/program',{bank:0,slot:s}).then(()=>setTimeout(load,120));
  const st=document.createElement('button');st.textContent='Store '+(s+1);st.onclick=()=>post('/api/store',{slot:s});$('snaps').append(b,st)}}
async function flash(){const f=$('fw').files[0];if(!f)return;const d=new FormData();d.append('update',f);$('fwm').textContent='uploading…';
 const r=await fetch('/update',{method:'POST',body:d});$('fwm').textContent=r.ok?'done, restarting':'failed'}
async function stats(){try{const s=await (await fetch('/api/stats')).json();
 $('bat').textContent=s.battery?('battery '+s.batteryPct+'% ('+(s.batteryMv/1000).toFixed(2)+' V)'+(s.batteryLow?' LOW':'')):'USB power';}catch(e){}}
pads();load();stats();setInterval(stats,5000);
</script></body></html>)HTML";

} // namespace soundpal
