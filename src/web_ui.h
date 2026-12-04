// Single-page web UI served at "/". Plain HTML/CSS/JS, no external files, so
// it also works on the setup hotspot with no internet.
#pragma once

#include <pgmspace.h>

static const char WEB_UI_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Thermostat</title>
<style>
:root{--bg:#f4f6f8;--card:#fff;--text:#1a1f24;--muted:#5d6773;--line:#dde2e7;--accent:#1f6feb;
--cool:#1f78d1;--heat:#d9480f;--ok:#2b8a3e;--bad:#c92a2a;--chip:#eef1f4}
@media (prefers-color-scheme:dark){:root{--bg:#0f1317;--card:#181d23;--text:#e7eaee;--muted:#98a2ae;
--line:#2a323b;--accent:#4c94ff;--cool:#4aa3ff;--heat:#ff7a45;--ok:#51cf66;--bad:#ff6b6b;--chip:#232a32}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--text);
font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{display:flex;align-items:center;gap:12px;padding:14px 16px;max-width:760px;margin:0 auto}
header h1{font-size:1.15rem;margin:0;flex:1}
nav{display:flex;gap:4px;max-width:760px;margin:0 auto;padding:0 16px;overflow-x:auto}
nav button{border:0;background:none;color:var(--muted);padding:8px 12px;border-radius:8px;font:inherit;cursor:pointer}
nav button.on{background:var(--card);color:var(--text);font-weight:600}
main{max-width:760px;margin:0 auto;padding:12px 16px 48px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin-bottom:12px}
.card h2{font-size:1rem;margin:0 0 10px}
.big{font-size:3.4rem;font-weight:300;line-height:1;margin:4px 0}
.muted{color:var(--muted)}.row{display:flex;gap:10px;flex-wrap:wrap;align-items:center}
.chip{background:var(--chip);border-radius:99px;padding:3px 10px;font-size:.85rem}
.chip.cool{color:var(--cool)}.chip.heat{color:var(--heat)}.chip.ok{color:var(--ok)}.chip.bad{color:var(--bad)}
.seg{display:flex;background:var(--chip);border-radius:10px;padding:3px;gap:3px;flex-wrap:wrap}
.seg button{flex:1;border:0;background:none;padding:9px 6px;border-radius:8px;font:inherit;color:var(--text);cursor:pointer;min-width:58px}
.seg button.on{background:var(--card);font-weight:600;box-shadow:0 1px 2px #0002}
.sp{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.spc{border:1px solid var(--line);border-radius:12px;padding:12px;text-align:center}
.spc .v{font-size:2rem;font-weight:500}.spc.h .v{color:var(--heat)}.spc.c .v{color:var(--cool)}
.pm{display:flex;justify-content:center;gap:10px;margin-top:6px}
.pm button{width:44px;height:40px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--text);font-size:1.3rem;cursor:pointer}
.banner{border-radius:10px;padding:10px 12px;margin-bottom:12px;background:#c92a2a22;color:var(--bad)}
label{display:block;margin:10px 0 4px;font-weight:500}
.f{display:grid;grid-template-columns:1fr 1fr;gap:4px 14px}
@media (max-width:560px){.f{grid-template-columns:1fr}.big{font-size:2.8rem}}
input,select{width:100%;padding:8px 10px;border:1px solid var(--line);border-radius:8px;background:var(--bg);color:var(--text);font:inherit}
input[type=checkbox]{width:auto;margin-right:6px}
.btn{border:0;background:var(--accent);color:#fff;padding:9px 16px;border-radius:9px;font:inherit;cursor:pointer}
.btn.sec{background:var(--chip);color:var(--text)}.btn.dan{background:var(--bad)}
.list{border:1px solid var(--line);border-radius:10px}
.li{display:flex;align-items:center;gap:8px;padding:10px 12px;border-top:1px solid var(--line)}
.li:first-child{border-top:0}.li span{flex:1}
.li button{border:0;background:var(--chip);color:var(--text);border-radius:7px;padding:5px 9px;cursor:pointer;font:inherit;font-size:.85rem}
.hint{font-size:.85rem;color:var(--muted);margin:4px 0 0}
#toast{position:fixed;left:50%;bottom:20px;transform:translateX(-50%);background:#222;color:#fff;padding:9px 16px;border-radius:10px;opacity:0;transition:opacity .2s;pointer-events:none}
#toast.show{opacity:.95}
progress{width:100%}
</style></head><body>
<header><h1 id="title">Thermostat</h1><span class="chip" id="net">…</span></header>
<nav><button data-t="home" class="on">Home</button><button data-t="wifi">Wi-Fi</button>
<button data-t="settings">Settings</button><button data-t="system">System</button></nav>
<main>
<section id="home">
 <div id="fault" class="banner" hidden>Temperature sensor fault: heating and cooling are off until it reads again.</div>
 <div class="card">
  <div class="muted">Indoor temperature</div>
  <div class="big" id="temp">--</div>
  <div class="row" id="chips"></div>
 </div>
 <div class="card"><h2>Mode</h2>
  <div class="seg" id="modes"><button data-m="off">Off</button><button data-m="cool">Cool</button>
  <button data-m="heat">Heat</button><button data-m="auto">Auto</button><button data-m="fan">Fan only</button></div>
  <h2 style="margin-top:14px">Fan</h2>
  <div class="seg" id="fan"><button data-f="0">Auto</button><button data-f="1">On</button></div>
 </div>
 <div class="card"><h2>Setpoints</h2>
  <div class="sp">
   <div class="spc h" id="heatBox"><div class="muted">Heat to</div><div class="v" id="heatV">--</div>
    <div class="pm"><button data-sp="heat" data-d="-1">−</button><button data-sp="heat" data-d="1">+</button></div></div>
   <div class="spc c"><div class="muted">Cool to</div><div class="v" id="coolV">--</div>
    <div class="pm"><button data-sp="cool" data-d="-1">−</button><button data-sp="cool" data-d="1">+</button></div></div>
  </div>
  <p class="hint" id="gapHint"></p>
 </div>
</section>

<section id="wifi" hidden>
 <div class="card"><h2>Connection</h2><div id="wstat" class="muted">…</div></div>
 <div class="card"><h2>Saved networks</h2>
  <p class="hint">Tried in this order. Up to 5.</p>
  <div class="list" id="wlist"></div>
 </div>
 <div class="card"><h2>Add or change a network</h2>
  <div class="f"><div><label>Network name (SSID)</label><input id="wssid" list="scanlist" autocomplete="off">
   <datalist id="scanlist"></datalist></div>
   <div><label>Password</label><input id="wpass" type="password" placeholder="leave empty to keep / open network"></div></div>
  <div class="row" style="margin-top:12px"><button class="btn" id="wsave">Save network</button>
   <button class="btn sec" id="wscan">Scan</button><span class="muted" id="wscanst"></span></div>
 </div>
</section>

<section id="settings" hidden>
 <form id="sf">
 <div class="card"><h2>Equipment</h2>
  <label><input type="checkbox" name="heatEnabled">Heat installed (W wire)</label>
  <label><input type="checkbox" name="fanWithHeat">Run the fan with heat (electric heat strips)</label>
 </div>
 <div class="card"><h2>Comfort</h2><div class="f">
  <div><label>Display units</label><select name="unitsF"><option value="1">°F</option><option value="0">°C</option></select></div>
  <div><label>Minimum gap heat → cool (<span class="u"></span>)</label><input name="deadband" type="number" step="0.5">
   <p class="hint">5 to 10 °F. Auto mode heats below the heat setpoint and cools above the cool setpoint.</p></div>
  <div><label>Swing each side of setpoint (<span class="u"></span>)</label><input name="hysteresis" type="number" step="0.1"></div>
  <div><label>Sensor calibration offset (<span class="u"></span>)</label><input name="offset" type="number" step="0.1"></div>
 </div></div>
 <div class="card"><h2>Equipment protection</h2><div class="f">
  <div><label>Compressor minimum off (min)</label><input name="minOffMin" type="number" min="2" max="15" step="1"></div>
  <div><label>Compressor minimum run (min)</label><input name="minOnMin" type="number" min="1" max="15" step="1"></div>
  <div><label>Fan run-on after a cycle (s)</label><input name="fanOverrunS" type="number" min="0" max="300" step="10"></div>
 </div></div>
 <div class="card"><h2>Screen brightness</h2><div class="f">
  <div><label>Day brightness (%)</label><input name="dayBrightness" type="number" min="1" max="100"></div>
  <div><label>Night brightness (%)</label><input name="nightBrightness" type="number" min="1" max="100"></div>
  <div><label>Day starts</label><input name="dayStart" type="time"></div>
  <div><label>Night starts</label><input name="nightStart" type="time"></div>
  <div><label><input type="checkbox" name="lightSensor">Use the light sensor instead</label>
   <p class="hint" id="ambient"></p></div>
  <div><label>Brightness above room light (%)</label><input name="lightOffsetPct" type="number" min="0" max="100"></div>
  <div><label>Never dimmer than (%)</label><input name="minBrightness" type="number" min="1" max="100"></div>
 </div></div>
 <div class="card"><h2>Clock</h2>
  <label>Time zone</label><select name="tzSel">
   <option value="EST5EDT,M3.2.0,M11.1.0">Eastern</option><option value="CST6CDT,M3.2.0,M11.1.0">Central</option>
   <option value="MST7MDT,M3.2.0,M11.1.0">Mountain</option><option value="MST7">Arizona</option>
   <option value="PST8PDT,M3.2.0,M11.1.0">Pacific</option><option value="AKST9AKDT,M3.2.0,M11.1.0">Alaska</option>
   <option value="HST10">Hawaii</option><option value="custom">Custom (POSIX TZ)…</option></select>
  <input name="timezone" style="margin-top:6px" hidden>
 </div>
 <div class="card"><h2>Home Assistant (MQTT)</h2>
  <p class="hint">Optional. Matter already works with Home Assistant's Matter integration; MQTT adds the fan setting and works without a Matter server.</p>
  <label><input type="checkbox" name="mqttEnabled">Enable MQTT</label>
  <div class="f"><div><label>Broker host</label><input name="mqttHost" placeholder="homeassistant.local"></div>
  <div><label>Port</label><input name="mqttPort" type="number"></div>
  <div><label>User</label><input name="mqttUser" autocomplete="off"></div>
  <div><label>Password</label><input name="mqttPass" type="password" placeholder="unchanged" autocomplete="new-password"></div>
  <div><label>Base topic</label><input name="mqttBaseTopic"></div>
  <div><label>Discovery prefix</label><input name="mqttDiscoveryPrefix"></div></div>
 </div>
 <div class="card"><h2>Access</h2><div class="f">
  <div><label>Web page password (user "admin")</label><input name="adminPassword" type="password" placeholder="unchanged" autocomplete="new-password">
   <p class="hint" id="pwHint"></p></div>
  <div><label>Setup hotspot password</label><input name="apPassword" type="password" placeholder="unchanged" autocomplete="new-password"></div>
  <div><label>Device name (hostname)</label><input name="hostname"></div>
 </div></div>
 <div class="row"><button class="btn" type="submit">Save settings</button></div>
 </form>
</section>

<section id="system" hidden>
 <div class="card"><h2>About</h2><div id="about" class="muted"></div></div>
 <div class="card" id="matterCard"><h2>Matter</h2><div id="matter" class="muted"></div>
  <div class="row" style="margin-top:10px"><button class="btn sec" id="unpair">Remove Matter pairing</button></div></div>
 <div class="card"><h2>Firmware update</h2>
  <p class="hint">Pick the <b>-ota.bin</b> file for this variant from the GitHub release. Heating and cooling pause during the update, and settings are kept.</p>
  <input type="file" id="fw" accept=".bin"><progress id="fwp" value="0" max="100" hidden></progress>
  <div class="row" style="margin-top:10px"><button class="btn" id="fwgo">Install update</button>
   <a class="btn sec" href="https://github.com/peepsnet/Home-Thermostat/releases" target="_blank" rel="noopener">Releases</a></div>
 </div>
 <div class="card"><h2>Backup</h2>
  <p class="hint" id="bkHint"></p>
  <div class="row"><a class="btn sec" href="/api/backup" download>Download backup</a>
   <input type="file" id="rs" accept=".json" style="max-width:240px"><button class="btn sec" id="rsgo">Restore</button></div>
 </div>
 <div class="card"><h2>Restart</h2><div class="row">
  <button class="btn sec" id="reboot">Restart</button><button class="btn dan" id="reset">Factory reset</button></div>
  <p class="hint">Factory reset erases settings and saved Wi-Fi networks.</p></div>
</section>
</main>
<div id="toast"></div>
<script>
const $=s=>document.querySelector(s),$$=s=>[...document.querySelectorAll(s)];
let S=null,CFG=null;
const F=()=>S?S.unitsF:true;
const t2u=c=>F()?c*9/5+32:c, u2t=v=>F()?(v-32)*5/9:v, d2u=c=>F()?c*1.8:c, u2d=v=>F()?v/1.8:v;
const fmt=(c,dp)=>c==null?'--':t2u(c).toFixed(dp??(F()?0:1))+'°';
function toast(m){const t=$('#toast');t.textContent=m;t.classList.add('show');clearTimeout(t._h);t._h=setTimeout(()=>t.classList.remove('show'),2600)}
async function api(path,body,method){
 const o=body!==undefined?{method:method||'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)}:{};
 const r=await fetch(path,o);let j={};try{j=await r.json()}catch(e){}
 if(!r.ok)throw new Error(j.error||('HTTP '+r.status));return j}
$$('nav button').forEach(b=>b.onclick=()=>{$$('nav button').forEach(x=>x.classList.toggle('on',x===b));
 $$('main>section').forEach(s=>s.hidden=s.id!==b.dataset.t);
 if(b.dataset.t==='wifi')loadWifi();if(b.dataset.t==='settings')loadSettings()});

function render(){
 if(!S)return;
 $('#temp').textContent=S.hasTemp?fmt(S.tempC,1):'--';
 $('#fault').hidden=!S.fault;
 const ch=[];
 if(S.y)ch.push('<span class="chip cool">Cooling</span>');
 if(S.w)ch.push('<span class="chip heat">Heating</span>');
 if(S.g&&!S.y&&!S.w)ch.push('<span class="chip">Fan running</span>');
 if(!S.y&&!S.w&&!S.g&&S.mode!=='off')ch.push('<span class="chip ok">Idle</span>');
 if(S.lockoutS>0&&!S.y)ch.push(`<span class="chip">Compressor rest ${Math.floor(S.lockoutS/60)}:${String(S.lockoutS%60).padStart(2,'0')}</span>`);
 if(S.maintenance)ch.push('<span class="chip bad">Updating</span>');
 if(S.time)ch.push(`<span class="chip">${S.time}</span>`);
 $('#chips').innerHTML=ch.join('');
 $$('#modes button').forEach(b=>{b.classList.toggle('on',b.dataset.m===S.mode);
  b.hidden=!S.heatEnabled&&(b.dataset.m==='heat'||b.dataset.m==='auto')});
 $$('#fan button').forEach(b=>b.classList.toggle('on',(b.dataset.f==='1')===S.fanOn));
 $('#heatBox').style.opacity=S.heatEnabled?1:.4;
 $('#heatV').textContent=fmt(S.heatC);$('#coolV').textContent=fmt(S.coolC);
 $('#gapHint').textContent=`Heat and cool stay at least ${d2u(S.deadbandC).toFixed(F()?0:1)}° apart.`;
 const w=S.wifi;$('#net').textContent=w.connected?`${w.ssid} · ${w.ip}`:(w.ap?`Setup hotspot ${w.apSsid}`:'Offline');
 $('#about').innerHTML=`Version <b>${S.version}</b> (${S.variant}, ${S.commit})<br>Up ${Math.floor(S.uptimeS/3600)} h ${Math.floor(S.uptimeS%3600/60)} min · Wi-Fi ${w.connected?w.rssi+' dBm':'off'} · MQTT ${S.mqtt.enabled?(S.mqtt.connected?'connected':'not connected'):'off'} · Screen ${S.display.brightness}%`;
 $('#title').textContent=S.hostname||'Thermostat';
 const m=S.matter;$('#matterCard').hidden=!m.enabled;
 if(m.enabled)$('#matter').innerHTML=m.commissioned?'Paired with a Matter controller.':
  `Not paired. In your Matter app choose Add device and enter <b>${m.code}</b>, or <a href="${m.qr}" target="_blank" rel="noopener">show the QR code</a>.`;
 $('#ambient').textContent=S.display.ambient>=0?`Room light now: ${S.display.ambient}%`:'No light sensor fitted on this board.';
}
async function poll(){try{S=await api('/api/state');render()}catch(e){$('#net').textContent='Disconnected'}}
setInterval(poll,3000);poll();

$$('#modes button').forEach(b=>b.onclick=async()=>{try{S=await api('/api/control',{mode:b.dataset.m});render()}catch(e){toast(e.message)}});
$$('#fan button').forEach(b=>b.onclick=async()=>{try{S=await api('/api/control',{fanOn:b.dataset.f==='1'});render()}catch(e){toast(e.message)}});
let spTimer=null,pend={};
$$('[data-sp]').forEach(b=>b.onclick=()=>{
 const k=b.dataset.sp,step=F()?1:0.5,cur=t2u(k==='heat'?S.heatC:S.coolC);
 const v=u2t(Math.round((cur+step*b.dataset.d)/step)*step);
 if(k==='heat'){S.heatC=v;if(S.coolC<v+S.deadbandC)S.coolC=v+S.deadbandC;pend.heatC=v}
 else{S.coolC=v;if(S.heatC>v-S.deadbandC)S.heatC=v-S.deadbandC;pend.coolC=v}
 render();clearTimeout(spTimer);
 spTimer=setTimeout(async()=>{const p=pend;pend={};try{S=await api('/api/control',p);render()}catch(e){toast(e.message)}},700)});

// --- Wi-Fi
async function loadWifi(){try{const w=await api('/api/wifi');
 $('#wstat').innerHTML=w.connected?`Connected to <b>${esc(w.ssid)}</b> · ${w.ip} · ${w.rssi} dBm`:
  (w.ap?`Not connected. Setup hotspot <b>${esc(w.apSsid)}</b> is on.`:'Not connected.');
 $('#wlist').innerHTML=w.saved.length?w.saved.map((n,i)=>`<div class="li"><span>${esc(n.ssid)}${n.hasPass?'':' <span class="muted">(open)</span>'}</span>
  ${i?`<button data-top="${i}">Move up</button>`:''}<button data-ed="${i}">Edit</button><button data-del="${i}">Delete</button></div>`).join(''):
  '<div class="li"><span class="muted">No saved networks</span></div>';
 $$('[data-top]').forEach(b=>b.onclick=()=>wpost({ssid:w.saved[b.dataset.top].ssid,first:true}));
 $$('[data-ed]').forEach(b=>b.onclick=()=>{$('#wssid').value=w.saved[b.dataset.ed].ssid;$('#wpass').value='';$('#wpass').focus()});
 $$('[data-del]').forEach(b=>b.onclick=async()=>{const s=w.saved[b.dataset.del].ssid;
  if(!confirm(`Forget "${s}"?`))return;try{await api('/api/wifi/delete',{ssid:s});loadWifi()}catch(e){toast(e.message)}});
}catch(e){toast(e.message)}}
async function wpost(b){try{await api('/api/wifi',b);toast('Saved');loadWifi()}catch(e){toast(e.message)}}
$('#wsave').onclick=()=>{const b={ssid:$('#wssid').value.trim()};const p=$('#wpass').value;if(p)b.pass=p;
 if(!b.ssid)return toast('Enter a network name');wpost(b);$('#wpass').value=''};
$('#wscan').onclick=async()=>{$('#wscanst').textContent='Scanning…';
 for(let i=0;i<20;i++){const r=await api('/api/wifi/scan').catch(()=>({done:false}));
  if(r.done){const seen=new Set();$('#scanlist').innerHTML=r.networks.sort((a,b)=>b.rssi-a.rssi)
   .filter(n=>n.ssid&&!seen.has(n.ssid)&&seen.add(n.ssid)).map(n=>`<option value="${esc(n.ssid)}">${n.rssi} dBm${n.secure?'':' open'}</option>`).join('');
   $('#wscanst').textContent=`${seen.size} networks found. Click the name box to pick one.`;return}
  await new Promise(r=>setTimeout(r,1000))}
 $('#wscanst').textContent='Scan timed out'};
function esc(s){return String(s).replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]))}

// --- Settings
const hm=m=>String(Math.floor(m/60)).padStart(2,'0')+':'+String(m%60).padStart(2,'0');
const mh=s=>{const[a,b]=s.split(':').map(Number);return a*60+b};
async function loadSettings(){try{CFG=await api('/api/settings');const f=$('#sf'),uF=CFG.unitsF;
 $$('.u').forEach(e=>e.textContent=uF?'°F':'°C');const d=c=>+(uF?c*1.8:c).toFixed(1);
 f.heatEnabled.checked=CFG.heatEnabled;f.fanWithHeat.checked=CFG.fanWithHeat;f.unitsF.value=uF?'1':'0';
 f.deadband.value=d(CFG.deadbandC);f.hysteresis.value=d(CFG.hysteresisC);f.offset.value=d(CFG.sensorOffsetC);
 f.minOffMin.value=CFG.minOffS/60;f.minOnMin.value=CFG.minOnS/60;f.fanOverrunS.value=CFG.fanOverrunS;
 f.dayBrightness.value=CFG.dayBrightness;f.nightBrightness.value=CFG.nightBrightness;
 f.dayStart.value=hm(CFG.dayStartMin);f.nightStart.value=hm(CFG.nightStartMin);
 f.lightSensor.checked=CFG.lightSensor;f.lightOffsetPct.value=CFG.lightOffsetPct;f.minBrightness.value=CFG.minBrightness;
 const known=[...f.tzSel.options].some(o=>o.value===CFG.timezone);f.tzSel.value=known?CFG.timezone:'custom';
 f.timezone.value=CFG.timezone;f.timezone.hidden=known;
 f.mqttEnabled.checked=CFG.mqttEnabled;f.mqttHost.value=CFG.mqttHost;f.mqttPort.value=CFG.mqttPort;f.mqttUser.value=CFG.mqttUser;
 f.mqttBaseTopic.value=CFG.mqttBaseTopic;f.mqttDiscoveryPrefix.value=CFG.mqttDiscoveryPrefix;f.hostname.value=CFG.hostname;
 f.mqttPass.value='';f.adminPassword.value='';f.apPassword.value='';
 $('#pwHint').textContent=CFG.hasAdminPassword?'A password is set. Type a new one to change it.':'No password: anyone on your network can change the thermostat. Setting one is recommended.';
 $('#bkHint').textContent=CFG.hasAdminPassword?'Backups include Wi-Fi and MQTT passwords, because this page is password protected.':'Backups leave out passwords until you set a web page password.';
}catch(e){toast(e.message)}}
$('#sf').tzSel.onchange=e=>{const f=$('#sf');f.timezone.hidden=e.target.value!=='custom';if(e.target.value!=='custom')f.timezone.value=e.target.value};
$('#sf').onsubmit=async e=>{e.preventDefault();const f=e.target,uF=f.unitsF.value==='1',c=v=>+(uF?v/1.8:v).toFixed(3);
 const b={heatEnabled:f.heatEnabled.checked,fanWithHeat:f.fanWithHeat.checked,unitsF:uF,
  deadbandC:c(+f.deadband.value),hysteresisC:c(+f.hysteresis.value),sensorOffsetC:c(+f.offset.value),
  minOffS:Math.round(+f.minOffMin.value*60),minOnS:Math.round(+f.minOnMin.value*60),fanOverrunS:+f.fanOverrunS.value,
  dayBrightness:+f.dayBrightness.value,nightBrightness:+f.nightBrightness.value,dayStartMin:mh(f.dayStart.value),nightStartMin:mh(f.nightStart.value),
  lightSensor:f.lightSensor.checked,lightOffsetPct:+f.lightOffsetPct.value,minBrightness:+f.minBrightness.value,
  timezone:f.tzSel.value==='custom'?f.timezone.value:f.tzSel.value,
  mqttEnabled:f.mqttEnabled.checked,mqttHost:f.mqttHost.value,mqttPort:+f.mqttPort.value,mqttUser:f.mqttUser.value,
  mqttBaseTopic:f.mqttBaseTopic.value,mqttDiscoveryPrefix:f.mqttDiscoveryPrefix.value,hostname:f.hostname.value};
 if(f.mqttPass.value)b.mqttPass=f.mqttPass.value;if(f.adminPassword.value)b.adminPassword=f.adminPassword.value;
 if(f.apPassword.value)b.apPassword=f.apPassword.value;
 try{await api('/api/settings',b);toast('Settings saved');loadSettings();poll()}catch(err){toast(err.message)}};

// --- System
$('#unpair').onclick=async()=>{if(!confirm('Remove the Matter pairing? You will need to add the thermostat to your Matter app again.'))return;
 try{await api('/api/matter/decommission',{});toast('Pairing removed')}catch(e){toast(e.message)}};
$('#fwgo').onclick=()=>{const file=$('#fw').files[0];if(!file)return toast('Choose a .bin file first');
 if(!/ota\.bin$/i.test(file.name)&&!confirm('This file name does not end in -ota.bin. Install anyway?'))return;
 const fd=new FormData();fd.append('firmware',file);const x=new XMLHttpRequest(),p=$('#fwp');p.hidden=false;
 x.upload.onprogress=e=>{if(e.lengthComputable)p.value=e.loaded*100/e.total};
 x.onload=()=>{let j={};try{j=JSON.parse(x.responseText)}catch(e){}
  if(x.status===200){toast('Installed. Restarting…');setTimeout(()=>location.reload(),15000)}else{toast(j.error||'Update failed');p.hidden=true}};
 x.onerror=()=>toast('Upload failed');x.open('POST','/api/update');x.send(fd)};
$('#rsgo').onclick=async()=>{const file=$('#rs').files[0];if(!file)return toast('Choose a backup file');
 try{const j=JSON.parse(await file.text());await api('/api/restore',j);toast('Restored');loadSettings();poll()}catch(e){toast(e.message)}};
$('#reboot').onclick=async()=>{if(!confirm('Restart the thermostat?'))return;await api('/api/reboot',{}).catch(()=>{});toast('Restarting…')};
$('#reset').onclick=async()=>{if(!confirm('Erase all settings and saved Wi-Fi networks?'))return;
 await api('/api/factory-reset',{}).catch(()=>{});toast('Reset. Connect to the setup hotspot to configure it again.')};
</script></body></html>)HTML";
