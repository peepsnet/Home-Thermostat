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
table{width:100%;border-collapse:collapse}td{padding:4px 6px 4px 0;vertical-align:top}.big{font-size:3.4rem;font-weight:300;line-height:1;margin:4px 0}
.muted{color:var(--muted)}.row{display:flex;gap:10px;flex-wrap:wrap;align-items:center}
.chip{background:var(--chip);border-radius:99px;padding:3px 10px;font-size:.85rem}
.chip.cool{color:var(--cool)}.chip.heat{color:var(--heat)}.chip.ok{color:var(--ok)}.chip.bad{color:var(--bad)}
.seg{display:grid;grid-template-columns:repeat(auto-fit,minmax(104px,1fr));background:var(--chip);border-radius:10px;padding:3px;gap:3px}
.seg button{border:0;background:none;padding:9px 6px;border-radius:8px;font:inherit;color:var(--text);cursor:pointer;min-width:0;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;text-align:center}
.seg button.on{background:var(--card);font-weight:600;box-shadow:0 1px 2px #0002}
.sp{display:grid;grid-template-columns:1fr 1fr;gap:12px}
.spc{border:1px solid var(--line);border-radius:12px;padding:12px;text-align:center}
.spc .v{font-size:2rem;font-weight:500}.spc.h .v{color:var(--heat)}.spc.c .v{color:var(--cool)}
.pm{display:flex;justify-content:center;gap:10px;margin-top:6px}
.pm button{width:44px;height:40px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--text);font-size:1.3rem;cursor:pointer}
.banner.info{background:#1f6feb22;color:var(--accent)}
svg text{fill:var(--muted);font-size:11px}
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
<nav><button data-t="home" class="on">Home</button>
<button data-t="history">History</button><button data-t="settings">Settings</button><button data-t="system">System</button><button data-t="debug" id="dbgTab" hidden>Debugging</button></nav>
<main>
<section id="home">
 <div id="testBan" class="banner" hidden></div>
 <div id="fault" class="banner" hidden>Temperature sensor fault: heating and cooling are off until it reads again.</div>
 <div id="freeze" class="banner" hidden>Freeze protection is heating the house because it dropped below the freeze limit.</div>
 <div id="longrun" class="banner" hidden></div>
 <div id="filterDue" class="banner info" hidden>Time to change the air filter. <button class="btn sec" id="filterReset2">I changed it</button></div>
 <div id="updBanner" class="banner info" hidden></div>
 <div class="card" style="text-align:center">
  <div class="muted">Indoor temperature</div>
  <div class="big" id="temp">--</div>
  <div class="muted" id="rh"></div>
  <div class="row" id="chips" style="justify-content:center"></div>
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
 <div class="card"><h2>Mode</h2>
  <div class="seg" id="modes"><button data-m="off">Off</button><button data-m="cool">Cool</button>
  <button data-m="heat">Heat</button><button data-m="auto">Auto</button><button data-m="fan">Fan only</button></div>
  <h2 style="margin-top:14px">Fan</h2>
  <div class="seg" id="fan"><button data-f="0">Auto</button><button data-f="1">On</button></div>
 </div>
 <div class="card"><h2>Schedule &amp; away</h2>
  <div id="schedLine" class="muted"></div>
  <div class="row" style="margin-top:10px">
   <div class="seg" id="hold" style="flex:2"><button data-h="none">Follow schedule</button><button data-h="temporary">Hold until next</button><button data-h="permanent">Hold</button></div>
   <button class="btn sec" id="awayBtn">Away</button></div>
 </div>
</section>

<section id="history" hidden>
 <div class="card"><h2>Last 24 hours</h2><div id="chart"></div>
  <p class="hint">Line: room temperature. Thin blue line: humidity (right axis). Dashed: heat and cool setpoints. Hover or touch the graph for the exact values at that time. The three strips under the graph show when the A/C (blue), heat (orange) and fan (grey) were running; the fan strip also lights up while cooling or heating with the fan.</p></div>
 <div class="card"><h2>Monthly usage</h2>
  <div class="row" style="align-items:center;justify-content:space-between;margin-bottom:8px"><button class="btn sec" id="calPrev" aria-label="Previous month">&lsaquo;</button><b id="calTitle"></b><button class="btn sec" id="calNext" aria-label="Next month">&rsaquo;</button></div>
  <div id="cal"></div>
  <p class="hint">Hours per day: <span style="color:var(--cool)">C</span> cool, <span style="color:var(--heat)">H</span> heat, <span class="muted">F</span> fan. The week column and month row add up each day. Total is cool plus heat (the fan runs along with them, so it is not added again). Up to a year back; days before the thermostat had a clock are missing.</p></div>
 <div class="card"><h2>Run time per day</h2><div id="monthLine" class="muted" style="margin-bottom:8px"></div><div id="bars"></div></div>
 <div class="card"><h2>Air filter</h2><div id="filterLine" class="muted"></div>
  <div class="row" style="margin-top:10px"><button class="btn sec" id="filterReset">I changed the filter</button></div></div>
</section>

<section id="settings" hidden>
 <div class="seg" id="sgNav" style="margin-bottom:12px">
  <button type="button" data-g="equip" class="on">Equipment</button><button type="button" data-g="comfort">Comfort</button>
  <button type="button" data-g="sched">Schedule</button><button type="button" data-g="alerts">Alerts</button>
  <button type="button" data-g="display">Display</button><button type="button" data-g="net">Time</button>
  <button type="button" data-g="integ">MQTT</button><button type="button" data-g="security">Security</button><button type="button" data-g="wifi">Wi-Fi</button></div>
 <form id="sf">
 <div class="card" data-g="equip"><h2>Equipment</h2>
  <label><input type="checkbox" name="heatEnabled">Heat installed (W wire)</label>
  <label><input type="checkbox" name="fanWithHeat">Run the fan with heat (electric heat strips)</label>
  <div class="f"><div><label>Board</label><select name="board"><option value="0">Detect automatically</option><option value="1">PanelLan 2.8" touchscreen</option><option value="2">ESP32-S3 DevKitC-1 (no screen)</option></select>
   <p class="hint">Sets which pins drive the relays and sensors. Changing it restarts the thermostat.</p></div></div>
  <div class="f"><div><label>Relay type</label><select name="relayActiveLow"><option value="1">Relay module (on when LOW)</option><option value="0">Active-HIGH driver (devkit / custom transistor driver)</option></select>
   <p class="hint">If the wrong type is set, the relays are on when they should be off. Changing it restarts the thermostat.</p></div></div>
 </div>
 <div class="card" data-g="comfort"><h2>Comfort</h2><div class="f">
  <div><label>Minimum gap heat → cool (<span class="u"></span>)</label><input name="deadband" type="number" step="0.5">
   <p class="hint">5 to 10 °F. Auto mode heats below the heat setpoint and cools above the cool setpoint.</p></div>
  <div><label>Swing each side of setpoint (<span class="u"></span>)</label><input name="hysteresis" type="number" min="0.5" step="0.5"></div>
  <div><label>Sensor calibration offset (<span class="u"></span>)</label><input name="offset" type="number" step="0.5"></div>
 </div></div>
 <div class="card" data-g="equip"><h2>Temperature sensor</h2><div class="f">
  <div><label>Room temperature from</label><select name="tempSource"><option value="1">SHT3x (temperature + humidity)</option><option value="0" id="dsOpt">DS18B20 probe</option></select>
   <p class="hint">The SHT3x is the default. The DS18B20 probe is only available on boards that have a probe pin (not the touchscreen board).</p></div>
 </div></div>
 <div class="card" data-g="equip"><h2>Equipment protection</h2><div class="f">
  <div><label>Compressor minimum off (min)</label><input name="minOffMin" type="number" min="2" max="15" step="1"></div>
  <div><label>Compressor minimum run (min)</label><input name="minOnMin" type="number" min="1" max="15" step="1"></div>
  <div><label>Fan run-on after a cycle (s)</label><input name="fanOverrunS" type="number" min="0" max="300" step="10"></div>
 </div></div>
 <div class="card" data-g="sched"><h2>Schedule</h2>
  <label><input type="checkbox" name="scheduleEnabled">Follow a schedule (needs Wi-Fi once to set the clock)</label>
  <div id="schedEd"></div>
  <div class="f"><div><label>Away: heat to (<span class="u"></span>)</label><input name="awayHeat" type="number" step="0.5"></div>
  <div><label>Away: cool to (<span class="u"></span>)</label><input name="awayCool" type="number" step="0.5"></div></div>
 </div>
 <div class="card" data-g="alerts"><h2>Alerts &amp; safety</h2><div class="f">
  <div><label><input type="checkbox" name="freezeProtect">Freeze protection (heat even when Off)</label></div>
  <div><label>Freeze limit (<span class="u"></span>)</label><input name="freeze" type="number" step="0.5"></div>
  <div><label>Long-run alert after (min, 0 = off)</label><input name="longRunAlertMin" type="number" min="0" max="600" step="10"></div>
  <div><label>Filter reminder after fan hours (0 = off)</label><input name="filterHours" type="number" min="0" max="2000" step="10"></div>
 </div></div>
 <div class="card" data-g="display"><h2>Screen</h2><div class="f">
  <div><label>Display units</label><select name="unitsF"><option value="1">°F</option><option value="0">°C</option></select></div>
  <div><label>Touchscreen rotation</label><select name="rotation"><option value="0">0° (normal)</option><option value="1">90° clockwise</option><option value="2">180° (upside down)</option><option value="3">270° clockwise</option></select></div>
  <div><label>Screensaver after (min idle, 0 = off)</label><input name="screensaverMin" type="number" min="0" max="240" step="1"></div>
  <div><label>Screensaver brightness (%)</label><input name="screensaverBright" type="number" min="1" max="100" step="1"></div>
 </div></div>
 <div class="card" data-g="display"><h2>Brightness</h2><div class="f">
  <div><label>Day brightness (%)</label><input name="dayBrightness" type="number" min="1" max="100"></div>
  <div><label>Night brightness (%)</label><input name="nightBrightness" type="number" min="1" max="100"></div>
  <div><label>Day starts</label><input name="dayStart" type="time"></div>
  <div><label>Night starts</label><input name="nightStart" type="time"></div>
 </div></div>
 <div class="card" data-g="display"><h2>Auto-brightness</h2><div class="f">
  <div><label><input type="checkbox" name="lightSensor">Auto-brightness (follow the light sensor; day/night brightness is used when off)</label>
   <p class="hint" id="ambient"></p></div>
  <div><label>Auto: minimum brightness (%)</label><input name="minBrightness" type="number" min="1" max="100"></div>
  <div><label>Auto: maximum brightness (%)</label><input name="maxBrightness" type="number" min="1" max="100"></div>
  <div><label>Auto: sensitivity (higher = brighter in dim rooms)</label><input name="lightSensitivity" type="range" min="0" max="100"></div>
 </div></div>
 <div class="card" data-g="net"><h2>Clock</h2>
  <label>Time zone</label><select name="tzSel">
   <option value="EST5EDT,M3.2.0,M11.1.0">Eastern</option><option value="CST6CDT,M3.2.0,M11.1.0">Central</option>
   <option value="MST7MDT,M3.2.0,M11.1.0">Mountain</option><option value="MST7">Arizona</option>
   <option value="PST8PDT,M3.2.0,M11.1.0">Pacific</option><option value="AKST9AKDT,M3.2.0,M11.1.0">Alaska</option>
   <option value="HST10">Hawaii</option><option value="custom">Custom (POSIX TZ)…</option></select>
  <input name="timezone" style="margin-top:6px" hidden autocapitalize="off" autocorrect="off" spellcheck="false">
  <div class="f" style="margin-top:10px">
   <div><label>Time server 1</label><input name="ntp0" placeholder="pool.ntp.org" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
   <div><label>Time server 2</label><input name="ntp1" placeholder="time.nist.gov" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
   <div><label>Time server 3</label><input name="ntp2" placeholder="optional" autocapitalize="off" autocorrect="off" spellcheck="false"></div></div>
  <p class="hint">The clock is set over the internet from these time servers (NTP) once Wi-Fi connects, tried in order. Your router or a local server works too. <span id="clockNow"></span></p>
  <h3 style="margin:14px 0 4px;font-size:1rem">Set the time manually</h3>
  <div class="row"><input type="datetime-local" id="mtime" style="max-width:230px"><button type="button" class="btn sec" id="mnow">Use this device's time</button><button type="button" class="btn" id="mset">Set time</button></div>
  <p class="hint">For when no time server can be reached. The thermostat has no battery-backed clock, so a manual time lasts only until it restarts or loses power. It is used for schedules meanwhile, and a time server takes over automatically as soon as one is reachable. Enter the time in the thermostat's time zone chosen above.</p>
 </div>
 <div class="card" data-g="integ"><h2>MQTT</h2>
  <p class="hint">Optional. Matter already works with Home Assistant's Matter integration; MQTT adds the fan setting and works without a Matter server.</p>
  <p class="hint">Turn MQTT on or off under Security &gt; Wireless and services.</p>
  <div class="f"><div><label>Broker host</label><input name="mqttHost" placeholder="homeassistant.local" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
  <div><label>Port</label><input name="mqttPort" type="number"></div>
  <div><label>User</label><input name="mqttUser" autocomplete="off" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
  <div><label>Password</label><input name="mqttPass" type="password" placeholder="unchanged" autocomplete="new-password" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
  <div><label>Base topic</label><input name="mqttBaseTopic" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
  <div><label>Discovery prefix</label><input name="mqttDiscoveryPrefix" autocapitalize="off" autocorrect="off" spellcheck="false"></div></div>
 </div>
 <div class="card" data-g="security"><h2>Wireless and services</h2>
  <p class="hint">Choose what the thermostat exposes. Turning Wi-Fi off switches off every network service below it; their own choices are kept. Changes marked * restart the thermostat. The touchscreen can always turn everything back on (Settings &gt; Wireless &amp; security), and so can the serial command <b>radios on</b>.</p>
  <div><label><input type="checkbox" name="wifiOn">Wi-Fi *</label></div>
  <div><label><input type="checkbox" name="apOn" class="nw">Setup hotspot (stops after 10 minutes without a client)</label></div>
  <div><label><input type="checkbox" name="bleOn">Bluetooth (Matter pairing) *</label></div>
  <div><label><input type="checkbox" name="matterOn" class="nw">Matter (Apple Home, Google Home, Home Assistant's Matter integration) *</label></div>
  <div><label><input type="checkbox" name="webOn" class="nw">This web page, captive portal and firmware upload *</label></div>
  <div><label><input type="checkbox" name="mqttEnabled" class="nw">MQTT (broker settings are in the MQTT section; separate from Matter)</label></div>
  <div><label><input type="checkbox" name="mdnsOn" class="nw">mDNS name (thermostat.local) *</label></div>
  <div><label><input type="checkbox" name="updateCheck" class="nw">Check GitHub for updates once a day</label></div>
  <div><label><input type="checkbox" name="ntpOn" class="nw">Clock sync (NTP) *</label></div>
  <div><label><input type="checkbox" name="improvOn">Serial setup over USB (Improv) *</label></div>
  <div><label><input type="checkbox" name="requirePw">Require a web page password: nothing can be changed here without one</label></div>
 </div>
 <div class="card" data-g="security"><h2>Device</h2><div class="f">
  <div><label>Device name (hostname)</label><input name="hostname" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
  <div><label>Setup hotspot password</label><input name="apPassword" type="password" placeholder="unchanged" autocomplete="new-password" autocapitalize="off" autocorrect="off" spellcheck="false"></div>
 </div><p class="hint">Saved Wi-Fi networks are under Settings &gt; Wi-Fi.</p></div>
 <div class="card" data-g="security"><h2>Web page password</h2><div class="f">
  <div><label>Password (user "admin")</label><input name="adminPassword" type="password" placeholder="unchanged" autocomplete="new-password" autocapitalize="off" autocorrect="off" spellcheck="false">
   <p class="hint" id="pwHint"></p></div>
 </div></div>
 <div class="row"><button class="btn" type="submit">Save settings</button><span class="muted">Saves every section.</span></div>
 </form>
<div id="wifi" hidden>
 <div class="card"><h2>Connection</h2><div id="wstat" class="muted">…</div></div>
 <div class="card"><h2>Saved networks</h2>
  <p class="hint">Tried in this order. Up to 5.</p>
  <div class="list" id="wlist"></div>
 </div>
 <div class="card"><h2>Add or change a network</h2>
  <div class="f"><div><label>Network name (SSID)</label><input id="wssid" list="scanlist" autocomplete="off" autocapitalize="off" autocorrect="off" spellcheck="false">
   <datalist id="scanlist"></datalist></div>
   <div><label>Password</label><input id="wpass" type="password" placeholder="leave empty to keep / open network" autocapitalize="off" autocorrect="off" spellcheck="false"></div></div>
  <div class="row" style="margin-top:12px"><button class="btn" id="wsave">Save network</button>
   <button class="btn sec" id="wscan">Scan</button><span class="muted" id="wscanst"></span></div>
 </div>
</div>
</section>

<section id="debug" hidden>
 <div class="card"><h2>Temperature sensors</h2><div id="dbgSens" class="muted"></div></div>
 <div class="card"><h2>Relays</h2><div id="dbgRelays" class="muted"></div>
  <p class="hint">Pin is the level read back from the output pin. Energised accounts for the relay type (active low or high). Wants is what the controller asks for; Commanded is what the firmware last applied.</p></div>
 <div class="card"><h2>System</h2><div id="dbgSys" class="muted"></div></div>
</section>
<section id="system" hidden>
 <div class="card"><h2>About</h2><div id="about" class="muted"></div></div>
 <div class="card" id="matterCard"><h2>Matter</h2><div id="matter" class="muted"></div>
  <div class="row" style="margin-top:10px"><button class="btn sec" id="unpair">Remove Matter pairing</button></div></div>
 <div class="card"><h2>Firmware update</h2>
  <div id="updStatus" class="muted"></div>
  <progress id="updProg" max="100" value="0" style="width:100%" hidden></progress>
  <div id="updDetail" class="muted"></div>
  <div class="row" style="margin:10px 0 14px"><button class="btn sec" id="updCheck">Check for update</button>
   <button class="btn" id="updInstall" hidden>Install update</button></div>
  <p class="hint">Or upload a file: pick the <b>HomeThermostat-thermostat-…-ota.bin</b> file from the GitHub release. Heating and cooling pause during the update, and settings are kept.</p>
  <input type="file" id="fw" accept=".bin"><progress id="fwp" value="0" max="100" hidden></progress>
  <div class="row" style="margin-top:10px"><button class="btn" id="fwgo">Install update</button>
   <a class="btn sec" href="https://github.com/peepsnet/Home-Thermostat/releases" target="_blank" rel="noopener">Releases</a></div>
 </div>
 <div class="card"><h2>Debugging</h2>
  <label><input type="checkbox" id="dbgChk">Show the Debugging tab (raw sensor readings and relay states)</label></div>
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
// Setpoints are always .0 or .5: whole °F show without a decimal.
const fmtSp=c=>{const h=Math.round(t2u(c)*2)/2;return(Number.isInteger(h)&&F()?h.toFixed(0):h.toFixed(1))+'°'};
function toast(m){const t=$('#toast');t.textContent=m;t.classList.add('show');clearTimeout(t._h);t._h=setTimeout(()=>t.classList.remove('show'),2600)}
async function api(path,body,method){
 const o=body!==undefined?{method:method||'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(body)}:{};
 const r=await fetch(path,o);let j={};try{j=await r.json()}catch(e){}
 if(!r.ok)throw new Error(j.error||('HTTP '+r.status));return j}
$$('nav button').forEach(b=>b.onclick=()=>{$$('nav button').forEach(x=>x.classList.toggle('on',x===b));
 $$('main>section').forEach(s=>s.hidden=s.id!==b.dataset.t);
 if(b.dataset.t==='settings')loadSettings();if(b.dataset.t==='history')loadHistory()});

function showGroup(g){$$('#sgNav button').forEach(b=>b.classList.toggle('on',b.dataset.g===g));
 $$('#sf .card[data-g]').forEach(c=>c.hidden=c.dataset.g!==g);$('#sf').hidden=g==='wifi';$('#wifi').hidden=g!=='wifi';if(g==='wifi')loadWifi();try{localStorage.sg=g}catch(e){}}
$$('#sgNav button').forEach(b=>b.onclick=()=>showGroup(b.dataset.g));
try{showGroup(localStorage.sg||'equip')}catch(e){showGroup('equip')}

function render(){
 if(!S)return;
 $('#temp').textContent=S.hasTemp?fmt(S.tempC,1):'--';
 $('#fault').hidden=!S.fault;
 $('#testBan').hidden=!S.test;
 if(S.test)$('#testBan').textContent=`TEST MODE (from the serial console): ${S.test.tempC!=null?'room temperature is faked at '+fmtSp(S.test.tempC):'using the real sensor'}. Ends by itself in ${Math.ceil(S.test.leftS/60)} min.`;
 $('#freeze').hidden=!S.freezeProtecting;
 $('#longrun').hidden=!S.longRunAlert;
 $('#longrun').textContent=`The ${S.y?'A/C':'heat'} has run over ${S.longRunAlertMin} minutes without reaching the setpoint. Check the equipment and the filter.`;
 $('#filterDue').hidden=!S.filter.due;
 const up=S.update;$('#updBanner').hidden=!up.available;
 if(up.available)$('#updBanner').textContent=`Firmware ${up.latest} is available. Install it from the System tab.`;
 $('#updStatus').textContent=`Installed: ${up.current}. ${up.status}${up.busy?' (working…)':''}`;
 $('#updInstall').hidden=!up.available;
 {const sg=up.stage||0,p=$('#updProg');p.hidden=!(sg>=2&&sg<=4);p.value=sg===2?up.percent:100;
  $('#updDetail').textContent=(up.progress||'').replace(/\n/g,' · ')}
 $('#rh').textContent=S.humidity!=null?`Humidity ${S.humidity}%`:'';
 const sc=S.schedule;
 let line=sc.away?'Away: using the away setpoints.':!sc.enabled?'Schedule is off (turn it on in Settings).':
  sc.hold==='permanent'?'Holding these setpoints until you resume the schedule.':
  sc.hold==='temporary'?`Holding until the next period${sc.next?' ('+sc.next+' at '+hm(sc.nextStartMin)+')':''}.`:
  `${sc.period||'Schedule'} period${sc.next?`; ${sc.next} at ${hm(sc.nextStartMin)}${sc.nextTomorrow?' tomorrow':''}`:''}.`;
 $('#schedLine').textContent=line;
 $$('#hold button').forEach(b=>{b.classList.toggle('on',b.dataset.h===sc.hold);b.disabled=!sc.enabled||sc.away});
 $('#awayBtn').textContent=sc.away?'Home again':'Away';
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
 $('#heatV').textContent=fmtSp(S.heatC);$('#coolV').textContent=fmtSp(S.coolC);
 $('#gapHint').textContent=`Heat and cool stay at least ${d2u(S.deadbandC).toFixed(F()?0:1)}° apart.`;
 const w=S.wifi;$('#net').textContent=w.connected?`${w.ssid} · ${w.ip}`:(w.ap?`Setup hotspot ${w.apSsid}`:'Offline');
 $('#about').innerHTML=`Version <b>${S.version}</b> (${S.commit})<br>${S.board}${S.boardAuto?' (detected)':''}<br>Up ${Math.floor(S.uptimeS/3600)} h ${Math.floor(S.uptimeS%3600/60)} min · Wi-Fi ${w.connected?w.rssi+' dBm':'off'} · MQTT ${S.mqtt.enabled?(S.mqtt.connected?'connected':'not connected'):'off'} · Screen ${S.display.brightness}%`;
 $('#title').textContent=S.hostname||'Thermostat';
 const m=S.matter;$('#matterCard').hidden=!m.enabled;
 if(m.enabled)$('#matter').innerHTML=m.commissioned?'Paired with a Matter controller.':
  `Not paired. In your Matter app choose Add device and enter <b>${m.code}</b>, or <a href="${m.qr}" target="_blank" rel="noopener">show the QR code</a>.`;
 $('#dbgTab').hidden=!S.showDebug;$('#dbgChk').checked=!!S.showDebug;
 if(!S.showDebug&&!$('#debug').hidden)$('nav button[data-t=home]').click();
 if(S.showDebug&&S.debug)renderDebug(S.debug);
 $('#ambient').textContent=S.display.ambient>=0?`Room light now: ${S.display.ambient}%`:'No light sensor fitted on this board.';
}
function renderDebug(d){
 const T=c=>c==null?'--':c.toFixed(2)+' °C / '+(c*1.8+32).toFixed(2)+' °F',row=(a,b)=>`<tr><td>${a}</td><td><b>${b}</b></td></tr>`;
 const ds=d.ds18b20,sh=d.sht31;
 $('#dbgSens').innerHTML='<table>'+row('DS18B20 (GPIO '+ds.pin+')',ds.found?'found, '+ds.devices+' on bus':'not found')
  +row('DS18B20 raw reading',ds.rawC!=null?T(ds.rawC)+' ('+ds.ageS+' s ago)':'none yet')
  +row('SHT3x',sh.found?(sh.reading?'found':'found, no recent reading'):'not found')
  +row('SHT3x temperature',sh.tempC!=null?T(sh.tempC):'--')+row('SHT3x humidity',sh.rh!=null?sh.rh.toFixed(1)+' %':'--')
  +row('Temperature source',d.tempSource)+row('Calibration offset',(d.offsetC>=0?'+':'')+d.offsetC.toFixed(2)+' °C')
  +row('Value the thermostat uses',T(d.usedC))+row('Sensor fault',d.fault?'YES':'no')+'</table>';
 const on=(v,t,f)=>`<span class="chip ${v?'ok':''}">${v?t:f}</span>`;
 $('#dbgRelays').innerHTML='<table><tr><td>Relay</td><td>GPIO</td><td>Pin</td><td>Energised</td><td>Wants</td><td>Commanded</td></tr>'+d.relays.list.map(r=>r.pin<0?`<tr><td>${r.name}</td><td colspan="5">not wired on this board</td></tr>`:
  `<tr><td>${r.name}</td><td>${r.pin}</td><td>${r.level?'HIGH':'LOW'}</td><td>${on(r.energised,'ON','off')}</td><td>${on(r.want,'on','off')}</td><td>${on(r.applied,'on','off')}</td></tr>`).join('')+'</table>'
  +'<div class="hint">System is: <b>'+d.relays.state+'</b> (controller wants: '+d.relays.wantState+'). Y = cooling (compressor), G = fan, W = electric heat.</div><div class="hint">Relay type: '+(d.relays.activeLow?'active low':'active high')+'</div>';
 const s=d.system;
 $('#dbgSys').innerHTML='<table>'+row('Wi-Fi signal',s.rssi?s.rssi+' dBm':'not connected')+row('Free memory',(s.heap/1024).toFixed(0)+' KB (lowest '+(s.heapMin/1024).toFixed(0)+' KB)')
  +row('Free PSRAM',(s.psram/1024).toFixed(0)+' KB')+row('Chip temperature',s.chipC.toFixed(1)+' °C')
  +(d.touch?row('Last touch (raw)',d.touch.rawX+', '+d.touch.rawY+' ('+d.touch.ageS+' s ago)')+row('Last touch (mapped, rotation '+d.touch.rotation+'°)',d.touch.x+', '+d.touch.y):'')
  +row('Light sensor',s.ambient>=0?s.ambientPct.toFixed(2)+' % (filtered)':'none')+(s.ambient>=0?row('Light sensor raw (unfiltered)',s.ambientRaw+' / 4095 counts, '+s.ambientMv+' mV'):'')+row('Backlight',s.backlight+' %')+'</table>'}
async function poll(){try{S=await api('/api/state');render()}catch(e){$('#net').textContent='Disconnected'}}
setInterval(poll,3000);poll();

$$('#modes button').forEach(b=>b.onclick=async()=>{try{S=await api('/api/control',{mode:b.dataset.m});render()}catch(e){toast(e.message)}});
$$('#fan button').forEach(b=>b.onclick=async()=>{try{S=await api('/api/control',{fanOn:b.dataset.f==='1'});render()}catch(e){toast(e.message)}});
$('#dbgChk').onchange=async e=>{try{await api('/api/settings',{showDebug:e.target.checked});await poll()}catch(x){toast(x.message);e.target.checked=!e.target.checked}};
let spTimer=null,pend={};
$$('[data-sp]').forEach(b=>b.onclick=()=>{
 const k=b.dataset.sp,step=F()?1:0.5,cur=t2u(k==='heat'?S.heatC:S.coolC);
 const q=cur/step,v=u2t((b.dataset.d>0?Math.floor(q+0.001)+1:Math.ceil(q-0.001)-1)*step);
 if(k==='heat'){S.heatC=v;if(S.coolC<v+S.deadbandC)S.coolC=v+S.deadbandC;pend.heatC=v}
 else{S.coolC=v;if(S.heatC>v-S.deadbandC)S.heatC=v-S.deadbandC;pend.coolC=v}
 render();clearTimeout(spTimer);
 spTimer=setTimeout(async()=>{const p=pend;pend={};try{S=await api('/api/control',p);render()}catch(e){toast(e.message)}},700)});

$$('#hold button').forEach(b=>b.onclick=async()=>{try{S=await api('/api/schedule',{hold:b.dataset.h});render()}catch(e){toast(e.message)}});
$('#awayBtn').onclick=async()=>{try{S=await api('/api/schedule',{away:!S.schedule.away});render()}catch(e){toast(e.message)}};
const resetFilter=async()=>{if(!confirm('Reset the filter timer?'))return;try{S=await api('/api/filter/reset',{});render();loadHistory()}catch(e){toast(e.message)}};
$('#filterReset').onclick=resetFilter;$('#filterReset2').onclick=resetFilter;
$('#updCheck').onclick=async()=>{await api('/api/update/check',{}).catch(e=>toast(e.message));toast('Checking…');setTimeout(poll,4000)};
$('#updInstall').onclick=async()=>{if(!confirm(`Install firmware ${S.update.latest}? Heating and cooling pause for about a minute.`))return;
 await api('/api/update/install',{}).catch(e=>toast(e.message));toast('Downloading and installing… the page reconnects when done.')};

// --- History
async function loadHistory(){try{const h=await api('/api/history');const sw=(CFG||await api('/api/settings')).hysteresisC||0;const NS='http://www.w3.org/2000/svg';
 const W=700,H=330,P=36,R=38,s=h.samples,n=s.length,iv=h.intervalMin,PB=H-92;
 if(!n){$('#chart').innerHTML='<p class="muted">No samples yet. One is recorded every 5 minutes.</p>'}else{
 const vals=[];s.forEach(r=>{if(r[0]!=null)vals.push(t2u(r[0]));if(r[2]!=null)vals.push(t2u(r[2]-sw));if(r[3]!=null)vals.push(t2u(r[3]+sw))});
 let lo=Math.floor(Math.min(...vals)-1),hi=Math.ceil(Math.max(...vals)+1);if(hi-lo<4)hi=lo+4;
 const rh=s.map(r=>r[1]).filter(v=>v!=null);let rl=0,rt=100;if(rh.length){rl=Math.max(0,Math.floor(Math.min(...rh)/10)*10-10);rt=Math.min(100,Math.ceil(Math.max(...rh)/10)*10+10);rt=rl+Math.max(20,Math.ceil((rt-rl)/20)*20);if(rt>100){rt=100;rl=Math.max(0,rt-Math.ceil((rt-rl)/20)*20)}}
 const x=i=>P+(W-P-R)*(n<2?0:i/(n-1)),y=v=>8+PB*(1-(t2u(v)-lo)/(hi-lo)),yr=v=>8+PB*(1-(v-rl)/(rt-rl));
 const path=(k,f)=>{let d='';s.forEach((r,i)=>{if(r[k]==null)return;d+=(d?'L':'M')+x(i).toFixed(1)+' '+f(r[k]).toFixed(1)});return d};
 const band=(k,c)=>{let o='',run=[];const fl=()=>{if(run.length){const up=run.map(i=>x(i).toFixed(1)+' '+y(s[i][k]+sw).toFixed(1)),dn=run.slice().reverse().map(i=>x(i).toFixed(1)+' '+y(s[i][k]-sw).toFixed(1));
   o+=`<polygon points="${up.concat(dn).join(' ')}" fill="${c}" opacity=".22" stroke="${c}" stroke-opacity=".35" stroke-width="1"/>`}run=[]};
  s.forEach((r,i)=>{if(r[k]==null)fl();else run.push(i)});fl();return o};
 const bandsSvg=sw>0?band(3,'#7ec8ff')+band(2,'#ffb366'):'';
 const showRh=localStorage.hRh!=='0'&&rh.length,nowMs=Date.now(),tAt=i=>nowMs-(n-1-i)*iv*60000;
 let g='';for(let k=0;k<=4;k++){const v=lo+(hi-lo)*k/4,yy=8+PB*(1-k/4);g+=`<line x1="${P}" x2="${W-R}" y1="${yy}" y2="${yy}" stroke="var(--line)"/><text x="2" y="${yy+4}">${v.toFixed(0)}°</text>`;
  if(showRh)g+=`<text x="${W-R+4}" y="${yy+4}" style="fill:var(--cool)">${(rl+(rt-rl)*k/4).toFixed(0)}%</text>`}
 const spanH=(n-1)*iv/60,stepH=spanH>16?3:spanH>8?2:1;let tk='';
 {const t0=tAt(0),d=new Date(t0);d.setMinutes(0,0,0);d.setHours(d.getHours()+1);
  for(;d.getTime()<=nowMs;d.setHours(d.getHours()+1)){if(d.getHours()%stepH)continue;const xx=x((d.getTime()-t0)/(iv*60000));if(xx<P+14||xx>W-R-14)continue;
   tk+=`<line x1="${xx.toFixed(1)}" x2="${xx.toFixed(1)}" y1="8" y2="${8+PB}" stroke="var(--line)" opacity=".5"/><text x="${xx.toFixed(1)}" y="${H-6}" text-anchor="middle">${d.toLocaleTimeString([],{hour:'numeric'})}</text>`}}
 let bars='';const bw=n<2?W-P-R:(W-P-R)/(n-1);
 [['A/C',1,'var(--cool)'],['Heat',4,'var(--heat)'],['Fan',2,'var(--muted)']].forEach((l,j)=>{const ty=H-78+j*16;
  bars+=`<rect x="${P}" y="${ty}" width="${W-P-R}" height="12" rx="2" fill="var(--line)" opacity=".35"/><text x="2" y="${ty+10}">${l[0]}</text>`;
  s.forEach((r,i)=>{if(r[4]&l[1]){const x0=Math.max(P,x(i)-bw/2),x1=Math.min(W-R,x(i)+bw/2);bars+=`<rect x="${x0.toFixed(1)}" y="${ty}" width="${Math.max(x1-x0,1.5).toFixed(1)}" height="12" fill="${l[2]}"/>`}})});
 $('#chart').innerHTML=`<label class="muted" style="font-size:.85rem"><input type="checkbox" id="hRh"${showRh?' checked':''}${rh.length?'':' disabled'}> Show humidity</label>
  <div style="position:relative"><svg id="hsvg" viewBox="0 0 ${W} ${H}" width="100%" role="img" aria-label="Temperature over the last day" style="touch-action:pan-y;display:block">${g}${tk}${bandsSvg}
  <path d="${path(2,y)}" fill="none" stroke="var(--heat)" stroke-dasharray="4 4"/><path d="${path(3,y)}" fill="none" stroke="var(--cool)" stroke-dasharray="4 4"/>
  ${showRh?`<path d="${path(1,yr)}" fill="none" stroke="var(--cool)" stroke-width="1.5" opacity=".8"/>`:''}
  <path d="${path(0,y)}" fill="none" stroke="var(--text)" stroke-width="2"/>${bars}
  <g id="hx" style="display:none;pointer-events:none"><line id="hxl" y1="8" y2="${H-64}" stroke="var(--muted)"/><circle id="hxt" r="4" fill="var(--text)"/><circle id="hxr" r="3.5" fill="var(--cool)"/></g></svg>
  <div id="htip" style="display:none;position:absolute;top:4px;pointer-events:none;background:var(--card,#222);border:1px solid var(--line);border-radius:10px;padding:6px 0;min-width:200px;font-size:.8rem;line-height:1.35;white-space:nowrap;box-shadow:0 2px 8px #0006"></div></div>`;
 $('#hRh').onchange=e=>{localStorage.hRh=e.target.checked?'1':'0';loadHistory()};
 const svg=$('#hsvg'),tip=$('#htip'),hx=$('#hx'),tu=v=>v==null?'–':t2u(v).toFixed(1)+'°';
 const show=ev=>{const r=svg.getBoundingClientRect(),vx=(ev.clientX-r.left)*W/r.width;
  const i=Math.max(0,Math.min(n-1,Math.round((vx-P)/(W-P-R)*(n-1))));if(vx<P-4||vx>W-R+4){hide();return}
  const q=s[i],xx=x(i),st=[q[4]&1?'A/C':'',q[4]&4?'Heat':'',q[4]&2?'Fan':''].filter(Boolean).join(', ')||'Idle';
  $('#hxl').setAttribute('x1',xx);$('#hxl').setAttribute('x2',xx);hx.style.display='';
  const c1=$('#hxt'),c2=$('#hxr');if(q[0]!=null){c1.setAttribute('cx',xx);c1.setAttribute('cy',y(q[0]));c1.style.display=''}else c1.style.display='none';
  if(showRh&&q[1]!=null){c2.setAttribute('cx',xx);c2.setAttribute('cy',yr(q[1]));c2.style.display=''}else c2.style.display='none';
  const dot=c=>`<i style="display:inline-block;width:9px;height:9px;border-radius:50%;margin-right:7px;background:${c}"></i>`,
   row=(c,l,v,sep)=>`<tr${sep?' style="border-top:1px solid var(--line)"':''}><td style="padding:${sep?'5px':'2px'} 12px 2px;color:var(--muted)">${dot(c)}${l}</td><td style="padding:${sep?'5px':'2px'} 12px 2px;text-align:right;font-weight:600;font-variant-numeric:tabular-nums">${v}</td></tr>`,
   bd=(l,c)=>`<span style="display:inline-block;margin-left:4px;padding:1px 8px;border-radius:9px;font-size:.75rem;color:#fff;background:${c}">${l}</span>`,
   badges=[q[4]&1?bd('A/C','var(--cool)'):'',q[4]&4?bd('Heat','var(--heat)'):'',q[4]&2?bd('Fan','var(--muted)'):''].join('')||'<span class="muted">Idle</span>';
  tip.innerHTML=`<div style="padding:2px 12px 5px;font-weight:600;border-bottom:1px solid var(--line)">${new Date(tAt(i)).toLocaleString([],{weekday:'short',hour:'numeric',minute:'2-digit'})}</div><table style="border-collapse:collapse;width:100%">${row('var(--text)','Temperature',tu(q[0]))}${showRh&&q[1]!=null?row('var(--cool)','Humidity',q[1].toFixed(0)+'%'):''}${row('var(--heat)','Heat setpoint',tu(q[2]),1)}${row('var(--cool)','Cool setpoint',tu(q[3]))}${row('transparent','Running',badges,1)}</table>`;
  tip.style.display='block';const px=xx/W*r.width,tw=tip.offsetWidth;tip.style.left=Math.max(0,Math.min(r.width-tw,px+12>r.width-tw?px-tw-12:px+12))+'px'};
 const hide=()=>{hx.style.display='none';tip.style.display='none'};
 svg.onpointermove=show;svg.onpointerdown=show;svg.onpointerleave=hide;svg.onpointercancel=hide}
 {const mo=h.month,f=m=>(m/60).toFixed(1)+' h';$('#monthLine').innerHTML=mo?`<b>This month (${String(mo.key).slice(4)}/${String(mo.key).slice(0,4)}):</b> Cool ${f(mo.coolMin)} · Heat ${f(mo.heatMin)} · Fan ${f(mo.fanMin)}`:'Monthly total starts once the clock is set.'}
 const d=h.days.slice().reverse();
 if(!d.length){$('#bars').innerHTML='<p class="muted">No full days recorded yet (the clock must be set).</p>'}else{
 const mx=Math.max(60,...d.map(e=>Math.max(e.coolMin,e.heatMin,e.fanMin)));
 $('#bars').innerHTML=d.map(e=>{const ds=String(e.date),lab=ds.slice(4,6)+'/'+ds.slice(6);
  const b=(m,c,l)=>`<div style="display:flex;align-items:center;gap:6px;font-size:.8rem"><span style="width:34px" class="muted">${l}</span><div style="height:8px;border-radius:4px;background:${c};width:${(m/mx*100).toFixed(1)}%"></div><span class="muted">${(m/60).toFixed(1)} h</span></div>`;
  return `<div style="margin-bottom:8px"><b>${lab}</b>${b(e.coolMin,'var(--cool)','Cool')}${b(e.heatMin,'var(--heat)','Heat')}${b(e.fanMin,'var(--muted)','Fan')}</div>`}).join('')}
 loadCal();$('#filterLine').textContent=h.filterLimit?`${h.filterHours} of ${h.filterLimit} fan hours used since the last filter change.`:`${h.filterHours} fan hours since the last reset. Reminder is off.`;
}catch(e){toast(e.message)}}

// --- Monthly usage calendar
let CALM=0;
async function loadCal(ym){try{const now=new Date(),cur=now.getFullYear()*100+now.getMonth()+1;
 if(!CALM)CALM=cur;if(ym)CALM=ym;
 const mAdd=(k,n)=>{let y=Math.floor(k/100),m=k%100-1+n;y+=Math.floor(m/12);m=((m%12)+12)%12;return y*100+m+1};
 const minM=mAdd(cur,-12);if(CALM<minM)CALM=minM;if(CALM>cur)CALM=cur;
 const u=await api('/api/usage?ym='+CALM),Y=Math.floor(CALM/100),M=CALM%100;
 const by={};u.days.forEach(r=>by[r[0]]=r);
 const hh=m=>m?(m/60).toFixed(1):'–',z=()=>[0,0,0],add=(a,r)=>{a[0]+=r[1];a[1]+=r[2];a[2]+=r[3]};
 const tot=a=>a[0]+a[1];
 const cell=(c,h,f,big)=>`<div style="font-size:${big?'.78':'.7'}rem;line-height:1.25"><span style="color:var(--cool)">${hh(c)}</span> <span style="color:var(--heat)">${hh(h)}</span> <span class="muted">${hh(f)}</span></div>`;
 const first=new Date(Y,M-1,1).getDay(),dim=new Date(Y,M,0).getDate(),wks=Math.ceil((first+dim)/7);
 let g='<div style="display:grid;grid-template-columns:repeat(7,1fr) 1.25fr;gap:3px;text-align:center">';
 ['S','M','T','W','T','F','S'].forEach(d=>g+=`<div class="muted" style="font-size:.75rem">${d}</div>`);g+='<div class="muted" style="font-size:.75rem">Week</div>';
 const mt=z();
 for(let w=0;w<wks;w++){const wt=z();let has=false;
  for(let c=0;c<7;c++){const d=w*7+c-first+1;
   if(d<1||d>dim){g+='<div></div>';continue}
   const r=by[d];if(r){add(wt,r);add(mt,r);has=true}
   g+=`<div style="border:1px solid var(--line);border-radius:6px;padding:2px 1px;min-height:46px"><div class="muted" style="font-size:.7rem">${d}</div>${r?cell(r[1],r[2],r[3]):'<div class="muted" style="font-size:.7rem">–</div>'}</div>`}
  g+=`<div style="border:1px solid var(--line);border-radius:6px;padding:2px 1px;background:var(--line);background:color-mix(in srgb,var(--line) 40%,transparent)"><div class="muted" style="font-size:.7rem">Total ${has?hh(tot(wt)):'–'}</div>${has?cell(wt[0],wt[1],wt[2]):''}</div>`}
 g+='</div>';
 const mn=new Date(Y,M-1,1).toLocaleString([],{month:'long',year:'numeric'});
 g+=`<div style="margin-top:8px"><b>${mn} total:</b> <span style="color:var(--cool)">Cool ${hh(mt[0])} h</span> · <span style="color:var(--heat)">Heat ${hh(mt[1])} h</span> · <span class="muted">Fan ${hh(mt[2])} h</span> · <b>Total ${hh(tot(mt))} h</b></div>`;
 if(!u.days.length)g+='<p class="muted">No usage recorded for this month.</p>';
 $('#cal').innerHTML=g;$('#calTitle').textContent=mn;
 $('#calPrev').disabled=CALM<=minM||(u.first&&CALM<=u.first);$('#calNext').disabled=CALM>=cur;
 $('#calPrev').onclick=()=>loadCal(mAdd(CALM,-1));$('#calNext').onclick=()=>loadCal(mAdd(CALM,1));
}catch(e){toast(e.message)}}

// --- manual time
$('#mnow').onclick=()=>{const d=new Date(),p=n=>String(n).padStart(2,'0');$('#mtime').value=`${d.getFullYear()}-${p(d.getMonth()+1)}-${p(d.getDate())}T${p(d.getHours())}:${p(d.getMinutes())}`};
$('#mset').onclick=async()=>{const v=$('#mtime').value;if(!v)return toast('Pick a date and time first');
 const m=v.match(/^(\d+)-(\d+)-(\d+)T(\d+):(\d+)/);if(!m)return toast('Invalid time');
 try{await api('/api/time',{year:+m[1],month:+m[2],day:+m[3],hour:+m[4],minute:+m[5]});toast('Time set');loadSettings()}catch(e){toast(e.message)}};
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
 f.heatEnabled.checked=CFG.heatEnabled;f.fanWithHeat.checked=CFG.fanWithHeat;f.relayActiveLow.value=CFG.relayActiveLow?'1':'0';f.board.value=String(CFG.board||0);f.unitsF.value=uF?'1':'0';f.rotation.value=String(CFG.rotation||0);
 f.deadband.value=d(CFG.deadbandC);f.hysteresis.value=d(CFG.hysteresisC);f.offset.value=d(CFG.sensorOffsetC);
 f.minOffMin.value=CFG.minOffS/60;f.minOnMin.value=CFG.minOnS/60;f.fanOverrunS.value=CFG.fanOverrunS;
 f.dayBrightness.value=CFG.dayBrightness;f.nightBrightness.value=CFG.nightBrightness;f.screensaverMin.value=CFG.screensaverMin;f.screensaverBright.value=CFG.screensaverBright;
 f.dayStart.value=hm(CFG.dayStartMin);f.nightStart.value=hm(CFG.nightStartMin);
 f.scheduleEnabled.checked=CFG.scheduleEnabled;
 const T=c=>+(uF?c*9/5+32:c).toFixed(1),names=['Wake','Leave','Return','Sleep'];
 const rows=(k,lab)=>`<p style="margin:12px 0 4px;font-weight:600">${lab}</p>`+CFG[k].map((p,i)=>`<div class="row" style="margin:4px 0">
  <label style="margin:0;width:90px"><input type="checkbox" data-k="${k}" data-i="${i}" data-f="on" ${p.on?'checked':''}>${names[i]}</label>
  <input style="width:110px" type="time" data-k="${k}" data-i="${i}" data-f="start" value="${hm(p.startMin)}">
  <span class="muted">heat</span><input style="width:70px" type="number" step="0.5" data-k="${k}" data-i="${i}" data-f="heat" value="${T(p.heatC)}">
  <span class="muted">cool</span><input style="width:70px" type="number" step="0.5" data-k="${k}" data-i="${i}" data-f="cool" value="${T(p.coolC)}"></div>`).join('');
 $('#schedEd').innerHTML=rows('weekday','Monday to Friday')+rows('weekend','Saturday and Sunday');
 f.awayHeat.value=T(CFG.awayHeatC);f.awayCool.value=T(CFG.awayCoolC);
 f.freezeProtect.checked=CFG.freezeProtect;f.freeze.value=T(CFG.freezeC);f.longRunAlertMin.value=CFG.longRunAlertMin;
 f.filterHours.value=CFG.filterHours;$('#dsOpt').hidden=$('#dsOpt').disabled=!CFG.hasDs18b20;f.tempSource.value=CFG.hasDs18b20?String(CFG.tempSource):'1';f.updateCheck.checked=CFG.updateCheck;
 f.lightSensor.checked=CFG.lightSensor;f.lightSensitivity.value=CFG.lightSensitivity;f.minBrightness.value=CFG.minBrightness;f.maxBrightness.value=CFG.maxBrightness;
 const known=[...f.tzSel.options].some(o=>o.value===CFG.timezone);f.tzSel.value=known?CFG.timezone:'custom';
 f.timezone.value=CFG.timezone;f.timezone.hidden=known;
 [0,1,2].forEach(i=>f['ntp'+i].value=(CFG.ntp||[])[i]||'');
 $('#clockNow').textContent=S&&S.time?'Thermostat time now: '+S.time+'.':'The clock is not set yet.';
 f.mqttEnabled.checked=CFG.mqttEnabled;f.mqttHost.value=CFG.mqttHost;f.mqttPort.value=CFG.mqttPort;f.mqttUser.value=CFG.mqttUser;
 f.mqttBaseTopic.value=CFG.mqttBaseTopic;f.mqttDiscoveryPrefix.value=CFG.mqttDiscoveryPrefix;f.hostname.value=CFG.hostname;
 f.mqttPass.value='';f.adminPassword.value='';f.apPassword.value='';
 ['wifiOn','apOn','bleOn','matterOn','webOn','mdnsOn','ntpOn','improvOn','requirePw'].forEach(k=>f[k].checked=!!CFG[k]);
 f.querySelectorAll('.nw').forEach(x=>x.disabled=!CFG.wifiOn);
 $('#pwHint').textContent=CFG.hasAdminPassword?'A password is set. Type a new one to change it.':'No password: anyone on your network can change the thermostat. Setting one is recommended.';
 $('#bkHint').textContent=CFG.hasAdminPassword?'Backups include Wi-Fi and MQTT passwords, because this page is password protected.':'Backups leave out passwords until you set a web page password.';
}catch(e){toast(e.message)}}
$('#sf').tzSel.onchange=e=>{const f=$('#sf');f.timezone.hidden=e.target.value!=='custom';if(e.target.value!=='custom')f.timezone.value=e.target.value};
$('#sf').onsubmit=async e=>{e.preventDefault();const f=e.target,uF=f.unitsF.value==='1',c=v=>+(uF?v/1.8:v).toFixed(3);
 const risky=[['wifiOn','Wi-Fi'],['webOn','the web page'],['apOn','the setup hotspot']].filter(([k])=>CFG[k]&&!f[k].checked).map(x=>x[1]);
 if(risky.length&&!confirm('Turn off '+risky.join(' and ')+'? This page will stop working, or become hard to reach, after the change. You can turn it back on from the touchscreen (Settings > Wireless & security) or with the serial command "radios on".'))return;
 const b={heatEnabled:f.heatEnabled.checked,fanWithHeat:f.fanWithHeat.checked,relayActiveLow:f.relayActiveLow.value==='1',board:+f.board.value,unitsF:uF,rotation:+f.rotation.value,
  deadbandC:c(+f.deadband.value),hysteresisC:c(+f.hysteresis.value),sensorOffsetC:c(+f.offset.value),
  minOffS:Math.round(+f.minOffMin.value*60),minOnS:Math.round(+f.minOnMin.value*60),fanOverrunS:+f.fanOverrunS.value,
  dayBrightness:+f.dayBrightness.value,nightBrightness:+f.nightBrightness.value,screensaverMin:+f.screensaverMin.value,screensaverBright:+f.screensaverBright.value,dayStartMin:mh(f.dayStart.value),nightStartMin:mh(f.nightStart.value),
  lightSensor:f.lightSensor.checked,lightSensitivity:+f.lightSensitivity.value,minBrightness:+f.minBrightness.value,maxBrightness:+f.maxBrightness.value,
  timezone:f.tzSel.value==='custom'?f.timezone.value:f.tzSel.value,ntp:[f.ntp0.value,f.ntp1.value,f.ntp2.value],
  mqttEnabled:f.mqttEnabled.checked,mqttHost:f.mqttHost.value,mqttPort:+f.mqttPort.value,mqttUser:f.mqttUser.value,
  mqttBaseTopic:f.mqttBaseTopic.value,mqttDiscoveryPrefix:f.mqttDiscoveryPrefix.value,hostname:f.hostname.value};
 const C=v=>+(uF?(v-32)*5/9:v).toFixed(2);
 const per=k=>[0,1,2,3].map(i=>{const q=s=>$(`[data-k="${k}"][data-i="${i}"][data-f="${s}"]`);
  return{on:q('on').checked,startMin:mh(q('start').value),heatC:C(+q('heat').value),coolC:C(+q('cool').value)}});
 Object.assign(b,{scheduleEnabled:f.scheduleEnabled.checked,weekday:per('weekday'),weekend:per('weekend'),
  awayHeatC:C(+f.awayHeat.value),awayCoolC:C(+f.awayCool.value),freezeProtect:f.freezeProtect.checked,freezeC:C(+f.freeze.value),
  longRunAlertMin:+f.longRunAlertMin.value,filterHours:+f.filterHours.value,tempSource:+f.tempSource.value,updateCheck:f.updateCheck.checked,wifiOn:f.wifiOn.checked,apOn:f.apOn.checked,bleOn:f.bleOn.checked,matterOn:f.matterOn.checked,webOn:f.webOn.checked,
  mdnsOn:f.mdnsOn.checked,ntpOn:f.ntpOn.checked,improvOn:f.improvOn.checked,requirePw:f.requirePw.checked});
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
