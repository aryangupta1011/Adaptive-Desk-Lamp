#pragma once

// Served from flash by control_local. No PC server, filesystem upload, or CDN.
static const char LOCAL_DASHBOARD_HTML[] PROGMEM = R"LAMP(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Adaptive Desk Lamp</title>
<style>
:root{font-family:system-ui,sans-serif;color:#17212b;background:#f4f6f8}
body{margin:0;padding:18px}main{max-width:480px;margin:5vh auto;padding:26px;background:white;border-radius:16px;box-shadow:0 8px 32px #17212b18}
h1{margin:0 0 8px;font-size:1.6rem}p{color:#52606d;line-height:1.4}
label.title{display:block;margin:22px 0 10px;font-weight:600}.row{display:flex;align-items:center;gap:16px}
input[type=range]{flex:1;accent-color:#d28225}output{min-width:3.5em;text-align:right;font-weight:700}
fieldset{display:flex;gap:12px;border:0;padding:0;margin:8px 0 24px}fieldset label{flex:1;margin:0;padding:12px;text-align:center;border:1px solid #b9c3cc;border-radius:10px}
fieldset label:has(input:checked){background:#fff0d9;border-color:#c97919}
#status{min-height:2.5em;padding:12px;background:#eef5f0;border-radius:8px}#status.error{background:#fdeaea;color:#8d1e1e}
button{padding:9px 14px;border:1px solid #9ba9b6;border-radius:8px;background:white}
</style></head>
<body><main>
<h1>Adaptive Desk Lamp</h1><p>Set the target light level and color.</p>
<label class="title" for="brightness">Target Desk Brightness</label>
<div class="row"><input id="brightness" type="range" min="0" max="100" step="1" disabled><output id="value">--%</output></div>
<label class="title">Temperature setting</label>
<fieldset><label><input type="radio" name="color" value="warm" disabled>Warm</label><label><input type="radio" name="color" value="cool" disabled>Cool</label></fieldset>
<label class="title" for="tof">Occupancy sensing</label>
<p><label><input id="tof" type="checkbox" disabled> Use ToF sensor</label></p>
<div id="status" role="status" aria-live="polite">Connecting to device...</div>
<p id="sensor">ToF status: waiting for device.</p><p id="wake"></p>
<button id="retry" type="button">Retry connection</button>
</main><script>
const slider=document.querySelector('#brightness'),value=document.querySelector('#value');
const colors=[...document.querySelectorAll('input[name="color"]')],tof=document.querySelector('#tof');
const status=document.querySelector('#status'),sensor=document.querySelector('#sensor'),wake=document.querySelector('#wake');
let current=null,busy=false;
function disable(yes){slider.disabled=yes;colors.forEach(c=>c.disabled=yes);tof.disabled=yes}
function show(s){slider.value=s.brightness;value.textContent=s.brightness+'%';colors.forEach(c=>c.checked=c.value===s.color);tof.checked=s.tof_enabled;
  const range=s.tof_mm===null?s.tof_status:s.tof_mm+' mm';
  sensor.textContent=s.tof_enabled?'ToF: '+s.occupancy+' ('+range+'); lamp '+(s.occupancy_gate?'held off by occupancy.':'allowed by occupancy.'):'ToF occupancy control is off.';
  wake.textContent=s.wake_reason==='tof'?'Last boot: ToF wake from deep sleep.':'Last boot: power on or reset.'}
function message(text,error){status.textContent=text;status.classList.toggle('error',!!error)}
async function request(options){const abort=new AbortController(),timer=setTimeout(()=>abort.abort(),4000);
  try{const response=await fetch('/api/settings',{cache:'no-store',signal:abort.signal,...options});
    const result=await response.json();if(!response.ok)throw Error(result.error||'Device rejected update');return result}
  finally{clearTimeout(timer)}}
async function refresh(){if(busy)return;try{const result=await request();if(busy)return;
    if(!current||result.revision!==current.revision)show(result);else{sensor.textContent=result.tof_enabled?'ToF: '+result.occupancy+' ('+(result.tof_mm===null?result.tof_status:result.tof_mm+' mm')+'); lamp '+(result.occupancy_gate?'held off by occupancy.':'allowed by occupancy.'):'ToF occupancy control is off.';wake.textContent=result.wake_reason==='tof'?'Last boot: ToF wake from deep sleep.':'Last boot: power on or reset.'}
    current=result;disable(false);message('Connected to Device: '+result.brightness+'% '+(result.color==='warm'?'Warm':'Cool')+' | ToF '+(result.tof_enabled?'On':'Off')+(result.settings_ready?'':' | No saved setting yet'))}
  catch(e){message('Connection error: '+e.message,true);disable(true)}}
async function save(){if(!current)return;busy=true;disable(true);message('Saving to device...');
  const color=colors.find(c=>c.checked)?.value,body=slider.value+','+color+','+(tof.checked?'1':'0');
  try{const result=await request({method:'POST',headers:{'Content-Type':'text/plain'},body});current=result;show(result);
    message('Connected to Device: '+result.brightness+'% '+(result.color==='warm'?'Warm':'Cool')+' | ToF '+(result.tof_enabled?'On':'Off'))}
  catch(e){show(current);message('Connection error: '+e.message,true)}finally{busy=false;disable(false)}}
slider.addEventListener('input',()=>value.textContent=slider.value+'%');slider.addEventListener('change',save);
colors.forEach(c=>c.addEventListener('change',save));tof.addEventListener('change',save);
document.querySelector('#retry').addEventListener('click',refresh);refresh();setInterval(refresh,1500);
</script></body></html>)LAMP";
