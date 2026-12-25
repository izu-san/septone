#pragma once
#include <string>

namespace obs {
inline std::string page(bool history) {
    return std::string(R"html(<!doctype html>
<html lang="en"><meta charset="utf-8"><title>Septone Live</title>
<style>
*{box-sizing:border-box}body{margin:0;background:transparent;color:#f5f4ff;font:22px system-ui;
font-variant-numeric:tabular-nums;width:1920px;height:1080px;overflow:hidden}
main{position:absolute;right:32px;top:32px;width:424px;padding:30px;
background:#10101df5;border-top:4px solid #a998ff;border-radius:12px}
small{display:block;font-weight:700;color:#bcaeff;font-size:16px;letter-spacing:2px}
h1{font-size:32px;line-height:1.2;margin:16px 0 4px;overflow-wrap:anywhere;
display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
p{color:#c4c4dc;margin:6px 0 18px;overflow:hidden;white-space:nowrap;text-overflow:ellipsis}
b{color:#fff;font-size:34px}section{background:#222233;border-radius:8px;padding:16px;margin:16px 0}
canvas{width:100%;height:96px}#keys{display:flex;gap:5px;margin:16px 0}
i{height:34px;flex:1;background:#403f57;border-radius:4px}i.on{background:#a998ff}
#judges{display:grid;grid-template-columns:repeat(3,1fr);gap:14px}
#layout{position:absolute;bottom:90px;left:470px;letter-spacing:20px;
background:#191927;border-radius:10px;font:bold 42px monospace}
#layout:not(:empty){padding:16px 0 16px 20px}
body.history main{top:auto;bottom:32px;width:720px;right:auto;left:32px}
.history #live,body:not(.history) #past{display:none}
table{width:100%;text-align:right;border-collapse:collapse}td,th{padding:6px;font-size:18px}
th{color:#bcaeff}td:first-child,th:first-child{text-align:left}
</style><body class=")html") +
           (history ? "history" : "live") + R"html(">
<main><small id="state">SEPTONE   /   CONNECTING</small><h1 id="title"></h1><p id="artist"></p>
<div id="live" hidden><small id="tempo"></small><section id="stats"></section>
<canvas id="density" width="728" height="192"></canvas><p id="peak"></p>
<div id="judges"></div><div id="keys"></div></div>
<div id="past"><canvas id="scores" width="1320" height="192"></canvas><p id="summary"></p>
<table><thead><tr><th>Date</th><th>Layout</th><th>EX</th><th>BP</th><th>Clear</th></tr></thead>
<tbody id="rows"></tbody></table></div>
</main><div id="layout"></div>
<script>
const historyPage=document.body.className==='history';
const el=id=>document.getElementById(id);
const text=(id,value)=>el(id).textContent=value;
const lamps=['No play','Failed','Assist','Light assist','Easy','Clear','Hard',
'EX Hard','FC','Perfect','Max'];
let backoff=250;
let hash='',state='',serial=0,next=0,busy=false,source,delay=500,controller;
function graph(id,values){
 const c=el(id),ctx=c.getContext('2d'),w=c.width/values.length;
 ctx.clearRect(0,0,c.width,c.height);
 const peak=values.reduce((a,b)=>Math.max(a,b),1);
 ctx.fillStyle='#a998ff';
 values.forEach((v,i)=>ctx.fillRect(i*w,c.height,Math.max(1,w-2),-v*c.height/peak));
}
async function refresh(){
 if(!hash||busy||Date.now()<next)return;
 const ticket=serial;
 let interval=0;
 busy=true;
 controller=new AbortController();
 const request=controller;
 const timer=setTimeout(()=>request.abort(),3000);
 try{
  const response=await fetch('/api/history?sha256='+hash,{signal:controller.signal});
  if(!response.ok)throw Error();
  const data=await response.json();
  if(ticket!==serial||data.sha256.toLowerCase()!==hash)return;
  interval=state.endsWith('RESULT')?1000:5000;
  backoff=250;
  const plays=data.plays;
  graph('scores',plays.map(p=>p.notes?p.exscore/(2*p.notes):0));
  text('summary',plays.length?plays.length+(plays.length===1?' play':' plays')+'   /   Best EX '+
   Math.max(...plays.map(p=>p.exscore)):'No saved plays');
  el('rows').replaceChildren();
  for(const p of plays.slice(-6).reverse()){
   const row=el('rows').insertRow();
   for(const v of [new Date(p.date*1000).toLocaleDateString(),p.randomOption,
    p.exscore,p.minbp,lamps[p.clear]])row.insertCell().textContent=v;
  }
 }catch{if(ticket===serial&&!el('rows').children.length)text('summary','History unavailable');}
 finally{clearTimeout(timer);if(ticket===serial){busy=false;
  next=Date.now()+(interval||backoff);
  if(!interval)backoff=Math.min(4000,2*backoff);}}
}
function keys(data){
 el('keys').replaceChildren();
 for(const [,held] of data.keys||[]){
  const key=document.createElement('i');
  if(held>=0)key.className='on';
  el('keys').append(key);
 }
}
function show(data){
 const playing=['PLAY','RESULT','COURSERESULT'].includes(data.state);
 const song=playing?data.song:data.selectedSong;
 const id=(playing?song?.sha256:data.selected)||'';
 const l=data.live||{};
 text('state','SEPTONE   /   '+(historyPage?'HISTORY':data.state||'WAITING'));
 text('title',song?[song.title,song.subtitle].join(' '):'');
 text('artist',song?.artist||'');
 if(historyPage){
  if(hash!==id||state!==data.state){
   if(hash!==id){text('summary','');text('rows','');graph('scores',[]);}
   hash=id;state=data.state;backoff=250;serial++;controller?.abort();busy=false;next=0;
  }
  refresh();return;
 }
 el('live').hidden=!song;
 text('layout',playing&&data.state==='PLAY'&&[0,3].includes(l.playState)?l.randomPattern||'':'');
 if(!song)return;
 for(const id of ['density','peak','judges','keys'])el(id).hidden=!playing;
 if(!playing){
  text('tempo',song.bpmMin+' – '+song.bpmMax+' BPM');
  text('stats',song.notes+' notes');text('judges','');text('keys','');return;
 }
 text('tempo',[l.tableLevel||'LV '+song.level,l.mainBpm+' BPM',l.randomOption].join('   /   '));
 const delta=l.exscore-l.bestNow;
 text('stats','EX '+l.exscore+'   '+(l.best?'('+(delta>=0?'+':'')+delta+')':''));
 const line=document.createElement('p');
 line.textContent=l.combo+' combo   /   '+l.gauge.toFixed(1)+'%';
 el('stats').append(line);
 graph('density',l.density);
 text('peak','Peak '+l.peakDensity+' notes/s');
 text('judges','');
 for(const name of ['pg','gr','gd','bd','pr','ms']){
  const count=l.judges[name];
  const cell=document.createElement('div'),label=document.createElement('small');
  label.textContent=name.toUpperCase();cell.append(label,String(count));el('judges').append(cell);
 }
 keys(data);
}
function connect(){
 source=new EventSource('/events');
 source.addEventListener('keys',e=>keys(JSON.parse(e.data)));
 source.onmessage=e=>{delay=500;show(JSON.parse(e.data));};
 source.onerror=()=>{
  source.close();keys({});show({});text('state','SEPTONE   /   RECONNECTING');
  setTimeout(connect,delay);delay=Math.min(8000,delay*2);
 };
}
connect();
</script></body></html>)html";
}
} // namespace obs
