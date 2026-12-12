#pragma once

// Страница пульта: состояние, кнопки по моторам, строка консоли, журнал.
// Esc на клавиатуре и красная кнопка — освободить оба вала.

#include <pgmspace.h>

static const char kWebPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="ru"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Kulager</title>
<style>
:root{--bg:#f3f4f6;--card:#fff;--fg:#1c2330;--mut:#667085;--line:#d8dce3;--btn:#eceff3;
--ok:#1e7f46;--warn:#a86412;--bad:#bf2e22}
@media (prefers-color-scheme:dark){:root{--bg:#121519;--card:#1b1f25;--fg:#e7e9ec;
--mut:#9aa3ae;--line:#2c323b;--btn:#272c34}}
*{box-sizing:border-box}
body{margin:0;font:15px/1.35 system-ui,-apple-system,sans-serif;background:var(--bg);color:var(--fg)}
header{position:sticky;top:0;z-index:1;display:flex;flex-wrap:wrap;gap:8px 12px;align-items:center;
padding:10px 16px;background:var(--card);border-bottom:1px solid var(--line)}
#state{font-weight:700;padding:4px 10px;border-radius:6px;color:#fff;background:var(--mut)}
#state.N{background:var(--ok)}#state.W{background:var(--warn)}#state.F{background:var(--bad)}
#issue{flex:1 1 200px;min-width:0}
#board{color:var(--mut);font-variant-numeric:tabular-nums}
#stop{background:var(--bad);color:#fff;border:0;font-weight:700;font-size:17px;padding:12px 20px}
main{display:grid;gap:12px;padding:12px 16px;grid-template-columns:repeat(auto-fit,minmax(min(100%,320px),1fr))}
section{background:var(--card);border:1px solid var(--line);border-radius:10px;padding:12px}
.wide{grid-column:1/-1}
h2{margin:0 0 8px;font-size:16px}h2 small{color:var(--mut);font-weight:400}
.kv{display:grid;grid-template-columns:auto 1fr;gap:2px 12px;margin-bottom:8px;font-variant-numeric:tabular-nums}
.kv span:nth-child(odd){color:var(--mut)}
.row{display:flex;flex-wrap:wrap;gap:6px;margin:6px 0;align-items:center}
button{background:var(--btn);color:var(--fg);border:1px solid var(--line);border-radius:6px;
padding:8px 12px;font-size:15px;cursor:pointer}
button:active{transform:translateY(1px)}
input{width:76px;padding:7px 8px;border:1px solid var(--line);border-radius:6px;background:var(--bg);
color:var(--fg);font-size:15px}
#cmd{flex:1 1 180px;width:auto}
#log{height:260px;overflow:auto;margin:0;padding:8px;border-radius:6px;background:var(--bg);
font:12px/1.4 ui-monospace,Menlo,monospace;white-space:pre-wrap;word-break:break-word}
.note{color:var(--mut);font-size:13px}
</style></head><body>
<header>
<span id="state">…</span><span id="issue"></span><span id="board"></span>
<button id="stop" onclick="send('x')">СТОП · Esc</button>
</header>
<main>
<section id="m1"></section>
<section id="m2"></section>
<section class="wide">
<h2>Оба мотора и плата</h2>
<div class="row">
<button onclick="send('* on')">* on</button><button onclick="send('* hold')">* hold</button>
<button onclick="send('* m 0')">* m 0</button><button onclick="send('* off')">* off</button>
<button onclick="send('reset')">reset</button><button onclick="send('scan')">scan</button>
<button onclick="send('s')">s</button><button onclick="send('stats')">stats</button>
<button onclick="send('wifi')">wifi</button>
</div>
<div class="row">
<input id="cmd" placeholder="команда консоли, например 1 m 90" autocomplete="off"
 onkeydown="if(event.key==='Enter'){sendCmd()}">
<button onclick="sendCmd()">Отправить</button>
</div>
<pre id="log"></pre>
<p class="note">Если страница перестанет опрашивать плату после команды движения,
оба вала освободятся. Список команд: help.</p>
</section>
</main>
<script>
const $=id=>document.getElementById(id);
const MODES={O:'выключен',L:'вал свободен',H:'удержание',M:'ход',V:'вращение'};
const LEVELS={N:'НОРМА',W:'ПРЕДУПРЕЖДЕНИЕ',F:'АВАРИЯ'};
function card(n){return `<h2>M${n} <small id="m${n}id"></small></h2>
<div class="kv"><span>Режим</span><span id="m${n}mode"></span>
<span>Позиция</span><span id="m${n}pos"></span><span>Уставка</span><span id="m${n}ref"></span>
<span>Скорость</span><span id="m${n}vel"></span><span>Момент</span><span id="m${n}tq"></span>
<span>Температура</span><span id="m${n}temp"></span><span>Ток</span><span id="m${n}i"></span>
<span>Потери связи</span><span id="m${n}loss"></span></div>
<div class="row"><button onclick="send('${n} on')">on</button><button onclick="send('${n} off')">off</button>
<button onclick="send('${n} hold')">hold</button><button onclick="send('${n} x')">x</button>
<button onclick="send('${n} zero')">zero</button></div>
<div class="row"><button onclick="send('${n} r -45')">−45°</button><button onclick="send('${n} r -10')">−10°</button>
<button onclick="send('${n} r 10')">+10°</button><button onclick="send('${n} r 45')">+45°</button></div>
<div class="row"><input id="m${n}m" value="90" inputmode="decimal">
<button onclick="send('${n} m '+$('m${n}m').value)">ход в, °</button>
<input id="m${n}v" value="30" inputmode="decimal">
<button onclick="send('${n} v '+$('m${n}v').value)">вращение, °/с</button></div>`}
$('m1').innerHTML=card(1);$('m2').innerHTML=card(2);
let lastLog=0,fails=0,calibrated=false;
function addLog(t){const l=$('log');const end=l.scrollTop+l.clientHeight>=l.scrollHeight-4;
l.textContent+=t+'\n';if(l.textContent.length>30000)l.textContent=l.textContent.slice(-20000);
if(end)l.scrollTop=l.scrollHeight}
async function send(line){line=String(line).trim();if(!line)return;
try{await fetch('/api/cmd',{method:'POST',headers:{'Content-Type':'text/plain','X-Kulager':'1'},body:line})}
catch(e){addLog('! нет связи с платой')}}
function sendCmd(){const c=$('cmd');send(c.value);c.value=''}
function f(x,d,u){return x==null?'—':x.toFixed(d)+(u||'')}
function render(s){const st=$('state');st.className=s.level;st.textContent=LEVELS[s.level]||s.level;
$('issue').textContent=s.issue||'';calibrated=s.cur_cal;
$('board').textContent=`VBAT ${f(s.vbat,1,' В')} · плата ${f(s.board,0,' °C')} · ${s.net}`;
s.m.forEach((m,k)=>{const n=k+1,fb=m.fb;
$(`m${n}id`).textContent='ID '+m.id;$(`m${n}mode`).textContent=MODES[m.mode]||m.mode;
$(`m${n}pos`).textContent=fb?f(m.pos,1,'°'):'—';
$(`m${n}ref`).textContent='HMV'.includes(m.mode)?f(m.ref,1,'°'):'—';
$(`m${n}vel`).textContent=fb?f(m.vel,1,' °/с'):'—';
$(`m${n}tq`).textContent=fb?f(m.torque,2,' Н·м'):'—';
$(`m${n}temp`).textContent=fb?m.temp+' °C'+(m.err?' · ошибка '+m.err:''):'—';
$(`m${n}i`).textContent=f(m.i,2,' А')+(m.i!=null&&!calibrated?' (шунт не откалиброван)':'');
$(`m${n}loss`).textContent=f(m.loss,2,' %')})}
async function poll(){try{const r=await fetch('/api/state',{cache:'no-store'});
if(!r.ok)throw 0;const s=await r.json();fails=0;render(s);
if(s.log<lastLog){lastLog=0;addLog('— плата перезапустилась —')}
if(s.log>lastLog){const lr=await fetch('/api/log?after='+lastLog,{cache:'no-store'});
for(const e of await lr.json()){addLog(e.t);lastLog=e.n}}}
catch(e){if(++fails===3){addLog('! нет связи с платой');$('state').className='';
$('state').textContent='НЕТ СВЯЗИ'}}
setTimeout(poll,250)}
document.addEventListener('keydown',e=>{if(e.key==='Escape')send('x')});
poll();
</script></body></html>)HTML";
