#pragma once

// Static HTML/CSS/JS for the Gevino web UI.
//
// Raw string literals keep quotes and backslashes readable. These are plain
// const char arrays: the target is a 32-bit Arduino with enough RAM. If this
// is ported to AVR, move them to PROGMEM and print them through FPSTR().
//
// Dynamic table rows and values are emitted from GevinoModbus_NPN_1.5.ino.

static const char WEB_IO_HEAD[] = R"PAGE(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gevino I/O</title>
<style>
body{font:15px system-ui;margin:20px;background:#111;color:#eee}
a,button{color:#7dd3fc;font:inherit;background:none;border:0;padding:0;cursor:pointer}
table{border-collapse:collapse}td{padding:3px 9px}
.btn{border:1px solid #555;border-radius:4px;padding:1px 6px;text-decoration:none}
.on{color:#4ade80}.off{color:#888}
.ok{color:#4ade80}.bad{color:#f87171}.dim{color:#888;font-size:.9rem}
section{border:1px solid #333;border-radius:8px;padding:12px;margin:14px 0;max-width:640px}
</style>
<h1>Gevino I/O</h1>
<p><a href="/">Refresh</a> | <a href="/dht">DHT</a> | <a href="/update">Maintenance</a> | Modbus clients: )PAGE";

static const char WEB_IO_MID[] = R"PAGE(</p>
<p><button id="pollBtn" onclick="togglePoll()">Start polling</button>
interval <select id="pollMs" onchange="restartPoll()">
<option value="2000">2 s</option>
<option value="1000" selected>1 s</option>
<option value="500">500 ms</option>
<option value="250">250 ms</option>
<option value="100">100 ms</option>
</select> <span id="pollState">off</span></p>
<noscript>Polling needs JavaScript; GET/Toggle links still work.</noscript>
<h2>Inputs</h2><table>)PAGE";

static const char WEB_IO_OUTPUT_HEAD[] = R"PAGE(</table>
<h2>Outputs</h2><table>)PAGE";

static const char WEB_IO_TAIL[] = R"PAGE(</table>
<script>
let timer=null,pollBusy=false;
function set(id,v){let e=document.getElementById(id);if(!e)return;e.textContent=v?'ON':'OFF';e.className=v?'on':'off'}
// Arduino Print::println() emits CRLF; split('\n') leaves a trailing '\r',
// so "1\r" !== '1' and every polled value would render as OFF. Trim each line.
function parse(t){t.trim().split('\n').forEach(line=>{let l=line.trim();let p=l.split('=');if(p.length==2)set(p[0],p[1]=='1')})}
function refresh(){fetch('/io/state').then(r=>r.text()).then(parse)}
function pollOnce(){if(!timer||pollBusy)return;pollBusy=true;fetch('/io/state').then(r=>r.text()).then(parse).then(()=>{pollBusy=false},()=>{pollBusy=false})}
function getInput(i){refresh()}
function toggleOutput(i){fetch('/toggle?i='+i+'&raw=1').then(r=>r.text()).then(parse)}
function pollMs(){let v=parseInt(document.getElementById('pollMs').value);if(isNaN(v))v=1000;return Math.max(100,Math.min(60000,v))}
function pollLabel(){let v=pollMs();return v>=1000?(v/1000)+' s':v+' ms'}
function restartPoll(){if(timer){clearInterval(timer);timer=setInterval(pollOnce,pollMs());document.getElementById('pollState').textContent=pollLabel()}}
function togglePoll(){if(timer){clearInterval(timer);timer=null;document.getElementById('pollBtn').textContent='Start polling';document.getElementById('pollState').textContent='off'}else{timer=setInterval(pollOnce,pollMs());document.getElementById('pollBtn').textContent='Stop polling';document.getElementById('pollState').textContent=pollLabel();refresh()}}
</script>
</body></html>)PAGE";

static const char WEB_DHT_HEAD[] = R"DHT(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gevino DHT</title>
<style>
body{font:15px system-ui;margin:20px;background:#111;color:#eee}
a,button{color:#7dd3fc;font:inherit;background:none;border:0;padding:0;cursor:pointer}
.btn{border:1px solid #555;border-radius:4px;padding:1px 6px;text-decoration:none}
.ok{color:#4ade80}.bad{color:#f87171}.dim{color:#888}
</style>
<h1>DHT22</h1>
<p><a href="/">I/O</a> | <a href="/dht">Refresh</a></p>
)DHT";

static const char WEB_DHT_JS[] = R"JS(<script>
let monTimer=null,queryTimer=null;
function el(id){return document.getElementById(id)}
function parseDht(t){
  let o={};
  t.trim().split('\n').forEach(line=>{let l=line.trim();let p=l.split('=');if(p.length==2)o[p[0]]=p[1]});
  let s=el('status');
  if(o.s=='1'){s.textContent='present / last read OK';s.className='ok'}
  else if(o.s=='0'){s.textContent='not detected / last read failed';s.className='bad'}
  else{s.textContent='unknown (no read yet)';s.className='dim'}
  el('hum').textContent=(o.h=='nan'?'--':o.h)+' %';
  el('temp').textContent=(o.t=='nan'?'--':o.t)+' °C';
  el('age').textContent=(o.a=='-1'?'never':o.a+' s ago');
  el('clients').textContent=o.c;
  el('monState').textContent=o.m=='1'?'on':'off';
}
function refreshDht(){fetch('/dht/state').then(r=>r.text()).then(parseDht)}
function getNow(){
  fetch('/dht/read').then(()=>{
    if(monTimer){refreshDht();return}
    let n=0;
    if(queryTimer)clearInterval(queryTimer);
    queryTimer=setInterval(()=>{refreshDht();if(++n>=5){clearInterval(queryTimer);queryTimer=null}},1000);
  });
}
function startMon(notify){
  if(monTimer)return;
  if(queryTimer){clearInterval(queryTimer);queryTimer=null}
  if(notify)fetch('/dht/mon?on=1');
  monTimer=setInterval(refreshDht,1000);
  el('monBtn').textContent='Stop polling';
  el('monState').textContent='on';
  refreshDht();
}
function stopMon(notify){
  if(queryTimer){clearInterval(queryTimer);queryTimer=null}
  if(monTimer){clearInterval(monTimer);monTimer=null}
  if(notify)fetch('/dht/mon?on=0');
  el('monBtn').textContent='Start polling';
  el('monState').textContent='off';
}
function toggleMon(){monTimer?stopMon(true):startMon(true)}
)JS";

// ---------------------------------------------------------------------------
// Authentication + OTA upload page
//
// Form controls share one visual style across WEB_LOGIN_PAGE,
// WEB_UPDATE_PAGE and WEB_OTA_DISABLED_PAGE:
//   inputs  : 6px 10px, #555 border, #1e293b background, #eee text
//   buttons : same + #7dd3fc text, pointer cursor
// Keep the three <style> blocks in sync when changing the form look.
// ---------------------------------------------------------------------------

static const char WEB_LOGIN_PAGE[] = R"LOGIN(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gevino login</title>
<style>
body{font:15px system-ui;margin:40px;background:#111;color:#eee}
input,button{font:inherit;padding:6px 10px;border-radius:5px;border:1px solid #555;background:#1e293b;color:#eee}
button{cursor:pointer;color:#7dd3fc}
.dim{color:#888;font-size:.9rem}
</style>
<h1>Gevino</h1>
<form method="post" action="/login">
<input type="password" name="pwd" autofocus required> <button>Login</button>
</form>
<p class="dim">Single-user access. Default password: pwd</p>
)LOGIN";

static const char WEB_UPDATE_PAGE[] = R"UPD(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gevino maintenance</title>
<style>
body{font:15px system-ui;margin:24px;background:#111;color:#eee}
a{color:#7dd3fc}
input[type=password],input[type=file]{font:inherit;padding:6px 10px;border-radius:5px;border:1px solid #555;background:#1e293b;color:#eee}
button{font:inherit;padding:6px 10px;border-radius:5px;border:1px solid #555;background:#1e293b;color:#7dd3fc;cursor:pointer}
.dim{color:#888;font-size:.9rem}
.ok{color:#4ade80}.bad{color:#f87171}
code{background:#1e293b;padding:2px 5px;border-radius:4px}
section{border:1px solid #333;border-radius:8px;padding:12px;margin:14px 0;max-width:640px}
</style>
<h1>Gevino maintenance</h1>
<p><a href="/">I/O</a> | <a href="/dht">DHT</a> | <a href="/logout">Logout</a></p>

<section>
<h2>Firmware update</h2>
<p class="dim">Select the compiled <code>.bin</code> (Arduino IDE: Sketch &rarr; Export compiled Binary)
or the ready <code>.ota</code> container produced by tools/Build-GevinoOta.ps1.
For a raw .bin this page adds the GEV1 header and CRC32; for a .ota it uploads the file as-is.
Modbus clients are disconnected and outputs are parked while staging.
After a successful upload a 30-second countdown probes for the new firmware and auto-refreshes;
you can also refresh manually at any time. The web session is RAM-only, so expect to log in again.</p>
<input type="file" id="fw"> <button onclick="upload()">Upload &amp; apply</button>
<p id="status" class="dim">Idle</p>
</section>

<section>
<h2>Change password</h2>
<form method="post" action="/password">
<p><input type="password" name="old" placeholder="current" required></p>
<p><input type="password" name="new" placeholder="new" required></p>
<button>Change</button>
</form>
</section>

<script>
const T=new Uint32Array(256);
for(let n=0;n<256;n++){let c=n;for(let k=0;k<8;k++)c=(c&1)?((c>>>1)^0xEDB88320):(c>>>1);T[n]=c>>>0}
function crc32(b){let c=0xFFFFFFFF;for(let i=0;i<b.length;i++)c=((c>>>8)^T[(c^b[i])&0xFF])>>>0;return (c^0xFFFFFFFF)>>>0}
function put32(a,o,v){a[o]=v&255;a[o+1]=(v>>>8)&255;a[o+2]=(v>>>16)&255;a[o+3]=(v>>>24)&255}
function readBuild(){
  return fetch('/io/state',{cache:'no-store'}).then(r=>r.ok?r.text():'').then(t=>{
    const m=t.match(/^build=(.*)$/m); return m?m[1]:'';
  }).catch(()=>'');
}
function rebootCountdown(s,oldBuild){
  let left=30, done=false;
  const finish=(msg)=>{if(done)return;done=true;s.textContent=msg+' Reloading...';s.className='ok';setTimeout(()=>location.reload(),600)};
  const tick=()=>{
    if(done)return;
    if(left<=0){finish('30 s elapsed, refreshing page.');return}
    s.textContent='Update staged. Rebooting - checking in '+left+' s (refresh manually any time)...';
    left--;
    if(left%2===0){
      readBuild().then(b=>{
        if(b && b!==oldBuild)finish('New firmware detected ('+b+').');
      });
    }
    setTimeout(tick,1000);
  };
  tick();
}
function upload(){
  const f=document.getElementById('fw').files[0], s=document.getElementById('status');
  if(!f){s.textContent='Select a file first';s.className='bad';return}
  s.textContent='Reading '+f.size+' bytes...';s.className='dim';
  readBuild().then(oldBuild=>Promise.all([oldBuild,f.arrayBuffer()])).then(([oldBuild,ab])=>{
    let p=new Uint8Array(ab), crc;
    const isOta = p.length>=256 && p[0]===0x47 && p[1]===0x56 && p[2]===0x47 && p[3]===0x31;
    if(isOta){
      // Already a GEV1 container: upload unchanged, reuse the header CRC.
      crc=(p[8]|(p[9]<<8)|(p[10]<<16)|(p[11]<<24))>>>0;
      s.textContent='Uploading container... (CRC 0x'+crc.toString(16).padStart(8,'0')+')';
    }else{
      // Raw Arduino .bin: build the 256-byte GEV1 header here.
      const h=new Uint8Array(256); crc=crc32(p);
      put32(h,0,0x31475647); put32(h,4,p.length); put32(h,8,crc); put32(h,12,0);
      const out=new Uint8Array(256+p.length); out.set(h); out.set(p,256); p=out;
      s.textContent='Uploading... (CRC 0x'+crc.toString(16).padStart(8,'0')+')';
    }
    return fetch('/update?crc='+crc.toString(16).padStart(8,'0'),
                 {method:'POST',headers:{'Content-Type':'application/octet-stream'},body:p})
      .then(r=>r.text().then(t=>({ok:r.ok,t:t,oldBuild:oldBuild})));
  }).then(r=>{
    s.textContent=r.t; s.className=r.ok?'ok':'bad';
    if(r.ok)rebootCountdown(s,r.oldBuild);
  }).catch(e=>{s.textContent='Upload failed: '+e;s.className='bad'});
}
</script>
)UPD";

static const char WEB_OTA_DISABLED[] = R"MSG(OTA is disabled: the .sketch_boot bootloader has not been generated.
Run ota_bootloader/Build-Bootloader.ps1, then recompile and flash once over USB.)MSG";

// Shown instead of the upload UI while GEVINO_OTA_SBOOT_AVAILABLE == 0, so
// clicking "Upload" can never silently do nothing.
static const char WEB_OTA_DISABLED_PAGE[] = R"DIS(<!doctype html><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Gevino maintenance - OTA disabled</title>
<style>
body{font:15px system-ui;margin:24px;background:#111;color:#eee}
a{color:#7dd3fc}
input[type=password]{font:inherit;padding:6px 10px;border-radius:5px;border:1px solid #555;background:#1e293b;color:#eee}
button{font:inherit;padding:6px 10px;border-radius:5px;border:1px solid #555;background:#1e293b;color:#7dd3fc;cursor:pointer}
section{border:1px solid #333;border-radius:8px;padding:12px;margin:14px 0;max-width:640px}
.ok{color:#4ade80}.bad{color:#f87171}.dim{color:#888;font-size:.9rem}
code{background:#1e293b;padding:2px 5px;border-radius:4px}
</style>
<h1>Gevino maintenance</h1>
<p><a href="/">I/O</a> | <a href="/dht">DHT</a> | <a href="/logout">Logout</a></p>
<section>
<h2 class="bad">Firmware OTA is disabled</h2>
<p>The second-stage <code>.sketch_boot</code> bootloader has not been generated / validated,
so <code>/update</code> would reject any image. The upload control is intentionally hidden.</p>
<p class="dim">To enable: run <code>ota_bootloader/Build-Bootloader.ps1</code>, recompile and
flash this sketch once over USB. Only do this with an SWD or double-tap RESET recovery path
available (see README: Recovery: dead native USB).</p>
</section>
<section>
<h2>Change password</h2>
<form method="post" action="/password">
<p><input type="password" name="old" placeholder="current" required></p>
<p><input type="password" name="new" placeholder="new" required></p>
<button>Change</button>
</form>
</section>
)DIS";
