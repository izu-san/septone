#pragma once
#include <string>

namespace obs {
inline std::string page(bool history) {
    return std::string(R"html(<!doctype html>
<html lang="en"><meta charset="utf-8"><title>Septone Live</title>
<style>
*{box-sizing:border-box}
[hidden]{display:none!important}
body{margin:0;width:1920px;height:1080px;overflow:hidden;color:#f5f4ff;
font:21px/1.2 system-ui,sans-serif;font-variant-numeric:tabular-nums}
section{position:absolute;left:1472px;width:424px;background:#191927;
padding:20px 24px;border-radius:10px;overflow:hidden}
header,.pair{display:flex;align-items:center;justify-content:space-between}
header,small,th{font-weight:700;letter-spacing:1px;font-size:16px;color:#c4c2dc}
strong{color:#bbaeff}
#song{top:24px;height:276px;padding-top:22px;border-top:4px solid #a998ff}
h1{margin:16px 0 6px;font-size:33px;line-height:1.12;overflow-wrap:anywhere;
display:-webkit-box;-webkit-line-clamp:2;-webkit-box-orient:vertical;overflow:hidden}
#artist,#meta,#level,#historyTitle{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#artist,#meta{color:#c4c2dc}
#chart{position:absolute;bottom:19px;left:24px;right:24px}
#level{font-weight:700;color:#bbaeff}
#meta{margin-top:6px;font-size:19px}
#score{top:308px;height:310px;background:#282344}
#ex{font-weight:760;font-size:84px;letter-spacing:-2px;line-height:1.12;margin-bottom:6px}
#combo,#delta{font-size:31px;font-weight:700}
#life{margin-top:20px;font-size:19px}
#track{height:18px;background:#10101d;margin-top:9px;border-radius:3px;position:relative}
#fill{height:100%;background:#a998ff;border-radius:3px}
#border{position:absolute;top:-3px;height:24px;width:3px;background:#fff}
#judges{top:626px;height:208px;padding-block:11px}
.judge{height:31px;display:grid;grid-template-columns:106px 1fr 77px;align-items:center}
.judge b{font-size:19px}
.judge span{text-align:right}
.judge div{background:#313144;height:10px}
.judge i{height:100%;display:block}
#input{top:842px;height:214px}
#keys{display:flex;gap:6px;margin-top:13px}
.key{flex:1;text-align:center;font-size:16px;color:#aaaac3}
.key b{display:grid;place-items:center;height:90px;background:#403f57;color:white;
border-radius:5px;font-size:19px;margin-bottom:10px}
.key:nth-child(odd):nth-child(-n+7) b{background:#d9d7ee;color:#10101d}
.key b.down{background:#65ecda!important;color:#10101d;box-shadow:inset 0 -7px #39a89a}
.key:nth-child(8){margin-left:10px}
#timeline{top:842px;left:24px;width:1440px;height:214px;padding:18px 24px}
#timeline header{font-size:18px}
#timeline canvas{display:block;margin-top:8px}
#layout{position:absolute;left:130px;top:591px;padding:4px;background:#191927;
display:flex;gap:4px;border-radius:5px}
#layout:empty{display:none}
#layout b{width:32px;height:32px;background:#d9d7ee;color:#10101d;text-align:center;
font:bold 23px/32px system-ui;border-radius:3px}
#layout b.even{background:#403f57;color:#fff}
#past{top:308px;height:526px;padding:15px 20px;background:#191927}
#historyTitle{margin:7px 0;font-size:19px}
#summary{font-size:16px;color:#c4c2dc;margin:6px 0}
table{width:100%;border-collapse:collapse;table-layout:fixed;text-align:right}
th,td{font-size:15px;white-space:nowrap;height:29px;overflow:hidden;text-overflow:ellipsis}
th{font-size:13px;letter-spacing:.4px;border-bottom:1px solid #403f57}
td:first-child,th:first-child{text-align:left;width:95px}
td:nth-child(2),th:nth-child(2){width:76px}
td:last-child,th:last-child{width:106px}
td:nth-child(4),th:nth-child(4){width:40px}
tr:first-child td{color:#bbaeff;font-weight:bold}
</style><body class=")html") +
           (history ? "history" : "live") + R"html(">
<section id="song" hidden><header><strong>SEPTONE</strong><span id="state"></span></header>
<h1 id="title"></h1><div id="artist"></div>
<div id="chart"><div class="pair"><span id="level"></span><b id="option"></b></div>
<div id="meta"></div></div></section>
<div id="live" hidden>
<section id="score">
<header>EX SCORE<strong id="rate"></strong></header><div id="ex"></div>
<header><span id="comboLabel">COMBO</span><span>VS BEST</span></header>
<div class="pair"><b id="combo"></b><strong id="delta"></strong></div>
<div class="pair" id="life"><span id="gauge"></span><b id="percent"></b></div>
<div id="track"><div id="fill"></div><div id="border"></div></div>
</section>
<section id="judges"></section>
<section id="input"><header>KEYS &amp; SCRATCH<small>AVG HOLD · ms</small></header>
<div id="keys"></div></section>
<section id="timeline"><header><span>NOTE DENSITY &nbsp; <strong id="peak"></strong></span>
<span id="progress"></span><span id="legend"></span></header>
<canvas id="plot" width="1392" height="150"></canvas></section>
<div id="layout"></div>
</div>
<section id="past" hidden>
<header>PLAY HISTORY<strong id="total"></strong></header>
<div id="historyTitle"></div><div id="summary"></div>
<div id="records" hidden><canvas id="scores" width="384" height="176"></canvas>
<table><thead><tr><th>DATE</th><th>CLEAR</th><th>EX</th><th>BP</th><th>LAYOUT</th></tr></thead>
<tbody id="rows"></tbody></table></div>
</section>
<script>
const historyPage=document.body.className==='history';
const el=id=>document.getElementById(id);
const text=(id,value)=>el(id).textContent=value;
const lamps=['No play','Failed','Assist','Light','Easy','Clear','Hard',
 'EX Hard','FC','Perfect','Max'];
const gauges=['Assist','Easy','Normal','Hard','EX Hard','Hazard'];
const grades=['PGREAT','GREAT','GOOD','BAD','POOR','MISS'];
const colors=['#65ecda','#5edcff','#a998ff','#ffab97','#f08dca','#c4c2dc'];
const signed=value=>value>0?'+'+value:String(value);
const clock=t=>Math.floor(t/60)+':'+String(Math.floor(t%60)).padStart(2,'0');
function part(parent,tag,value){
 const node=document.createElement(tag);
 parent.append(node);
 if(value!==undefined)node.textContent=value;
 return node;
}
function timeline(l){
 const ctx=el('plot').getContext('2d');
 const bins=l.density,n=bins.length,peak=Math.max(l.peakDensity,1);
 const x=t=>Math.min(1391,Math.max(0,1392*t/n));
 const pos=x(l.timeMs/1000);
 const width=Math.max(1,1392/n-1);
 ctx.clearRect(0,0,1392,150);
 ctx.fillStyle='#313144';
 for(const y of [8,64,120])ctx.fillRect(0,y,1392,1);
 bins.forEach((count,index)=>{
  let y=120;
  ctx.fillStyle='#514c6b';
  ctx.fillRect(x(index),y,width,-110*count/peak);
  l.judgeSec[index]?.forEach((v,i)=>{
   const h=110*v/peak;
   ctx.fillStyle=colors[i];
   ctx.fillRect(x(index),y,width,-h);
   y-=h;
  });
 });
 if(l.diffs.length){
  let scale=10;
  for(let i=1;i<l.diffs.length;i+=2)scale=Math.max(scale,Math.abs(l.diffs[i]));
  ctx.strokeStyle='#c4c2dc';ctx.lineWidth=1;ctx.setLineDash([6,6]);
  ctx.beginPath();ctx.moveTo(0,64);ctx.lineTo(1392,64);ctx.stroke();ctx.setLineDash([]);
  ctx.strokeStyle='#ffcf84';ctx.lineWidth=3;ctx.beginPath();
  for(let i=0;i<l.diffs.length;i+=2)ctx.lineTo(x(l.diffs[i]),64-52*l.diffs[i+1]/scale);
  ctx.stroke();
 }
 ctx.fillStyle='#fff';ctx.fillRect(pos,0,3,122);
 ctx.font='16px system-ui';ctx.fillStyle='#c4c2dc';
 for(let i=0;i<=6;i++){
  ctx.textAlign=i===0?'left':i===6?'right':'center';
  ctx.fillText(clock(n*i/6),232*i,145);
 }
 text('peak','Peak '+l.peakDensity+' notes/s');
 text('progress',clock(Math.min(n,Math.max(0,l.timeMs/1000)))+' / '+clock(n));
 text('legend',l.diffs.length?'┄   Even     ━   EX vs best':'');
 el('legend').style.color='#ffcf84';
}
function trend(values,title,color,y){
 const ctx=el('scores').getContext('2d');
 const high=Math.max(...values),low=Math.min(...values);
 ctx.fillStyle=color;ctx.font='bold 15px system-ui';ctx.textAlign='left';
 ctx.fillText(title,0,y+16);ctx.textAlign='right';ctx.fillText(values.at(-1),384,y+16);
 ctx.fillStyle='#aaaac3';ctx.font='14px system-ui';
 ctx.fillText(high,43,y+37);
 if(low!==high)ctx.fillText(low,43,y+78);
 const points=values.map((v,i)=>[values.length===1?218:54+324*i/(values.length-1),
  y+53+(high===low?0:22-44*(v-low)/(high-low))]);
 ctx.strokeStyle='#403f57';ctx.lineWidth=1;ctx.strokeRect(53,y+26,328,54);
 ctx.beginPath();ctx.strokeStyle=color;ctx.lineWidth=2;
 for(const point of points)ctx.lineTo(...point);
 ctx.stroke();ctx.fillStyle=color;
 for(const point of points){ctx.beginPath();ctx.arc(...point,2.6,0,7);ctx.fill();}
}
function drawHistory(plays){
 el('records').hidden=!plays.length;
 text('total',plays.length+' '+(plays.length===1?'play':'plays'));
 text('summary',plays.length?'Oldest → latest    ·    Best EX '+
  Math.max(...plays.map(p=>p.exscore)):'No saved plays');
 if(!plays.length)return;
 el('scores').getContext('2d').clearRect(0,0,384,176);
 trend(plays.map(p=>p.exscore),'EX SCORE','#65ecda',0);
 trend(plays.map(p=>p.minbp),'MIN BP','#ffab97',88);
 el('rows').replaceChildren();
 for(const p of plays.slice(-7).reverse()){
  const row=el('rows').insertRow();
  const d=new Date(p.date*1000);
  const stamp=[d.getFullYear(),d.getMonth()+1,d.getDate()].map(v=>String(v).padStart(2,'0'));
  for(const v of [stamp.join('/'),lamps[p.clear],p.exscore,p.minbp,p.randomOption]){
   row.insertCell().textContent=v;
  }
 }
}
let firstLoad=true;
let hash='',serial=0,next=0,busy=false,source,delay=500,controller,backoff=250;
async function refresh(){
 if(!hash||busy||Date.now()<next)return;
 const ticket=serial;
 let interval=0;
 busy=true;
 const request=controller=new AbortController();
 const timer=setTimeout(()=>request.abort(),3000);
 try{
  const response=await fetch('/api/history?sha256='+hash,{signal:request.signal});
  if(!response.ok)throw Error();
  const data=await response.json();
  if(ticket!==serial||data.sha256.toLowerCase()!==hash)return;
  interval=firstLoad?1000:5000;
  firstLoad=false;
  backoff=250;
  drawHistory(data.plays);
 }catch{
  if(ticket===serial&&el('records').hidden)text('summary','History unavailable · retrying');
 }finally{
  clearTimeout(timer);
  if(ticket===serial){
   busy=false;
   next=Date.now()+(interval||backoff);
   if(!interval)backoff=Math.min(4000,2*backoff);
  }
 }
}
function historyView(data){
 const id=data.state==='MUSICSELECT'?data.selected||'':'';
 el('past').hidden=!id;
 if(hash!==id){
  firstLoad=true;hash=id;serial++;controller?.abort();busy=false;next=0;backoff=250;
  el('records').hidden=true;
  text('total','');text('summary','Loading history…');
 }
 text('historyTitle',data.selectedSong?.title||'');
 refresh();
}
function keys(data){
 if(historyPage)return;
 const root=el('keys');
 root.replaceChildren();
 (data.keys||[]).forEach(([,held,average],i)=>{
  const cell=part(root,'div');cell.className='key';
  const key=part(cell,'b',i<7?i+1:i===7?'↻':'↺');
  if(held>=0)key.className='down';
  part(cell,'span',average<0?'–':average);
 });
}
function play(l,data){
 const ex=data.score?.exscore??l.exscore;
 text('ex',ex);
 el('ex').style.fontSize=String(ex).length>6?'70px':'84px';
 text('rate',l.totalNotes?(ex*50/l.totalNotes).toFixed(2)+'%':'');
 text('comboLabel',data.score?'MAX COMBO':'COMBO');
 text('combo',data.score?.combo??l.combo);
 text('delta',l.best?signed(ex-l.bestNow):'—');
 text('gauge',(gauges[l.gaugeType]||'Course')+' gauge');
 text('percent',l.gauge.toFixed(1)+'%');
 el('fill').style.width=l.gauge+'%';
 el('border').hidden=!l.gaugeBorder;
 el('border').style.left=l.gaugeBorder+'%';
 const counts=['pg','gr','gd','bd','pr','ms'].map(name=>l.judges[name]);
 const largest=Math.max(1,...counts);
 el('judges').replaceChildren();
 counts.forEach((count,i)=>{
  const row=part(el('judges'),'div');row.className='judge';
  part(row,'b',grades[i]).style.color=colors[i];
  const fill=part(part(row,'div'),'i');
  fill.style.background=colors[i];fill.style.width=(100*count/largest)+'%';
  part(row,'span',count);
 });
 el('layout').replaceChildren();
 if(data.state==='PLAY'&&[0,3].includes(l.playState)){
  for(const digit of l.randomPattern||''){
   part(el('layout'),'b',digit).className=digit%2?'odd':'even';
  }
 }
 timeline(l);keys(data);
}
function show(data){
 if(historyPage)return historyView(data);
 const playing=['PLAY','RESULT','COURSERESULT'].includes(data.state);
 const song=playing?data.song:data.selectedSong;
 const l=playing?data.live:song;
 el('live').hidden=!playing;
 el('song').hidden=false;
 text('state',playing?(data.state==='PLAY'?'NOW PLAYING':'RESULT'):
  data.state==='MUSICSELECT'?'SONG SELECT':data.state==='CONFIG'?'SETTINGS':'RECONNECTING');
 text('title',song?[song.title,song.subtitle].join(' '):'');
 text('artist',song?.artist||'');
 text('level',playing?l.tableLevel||'Level '+song.level:'');
 text('option',playing?l.randomOption:'');
 const bpm=l?.bpmMin===l?.bpmMax?l?.bpmMin:l?.bpmMin+'–'+l?.bpmMax;
 text('meta',song?bpm+' BPM   ·   '+(l.totalNotes??l.notes)+' notes':'');
 if(playing)play(l,data);
}
function connect(){
 source=new EventSource('/events');
 source.addEventListener('keys',e=>keys(JSON.parse(e.data)));
 source.onmessage=e=>{delay=500;show(JSON.parse(e.data));};
 source.onerror=()=>{
  source.close();keys({});show({});
  setTimeout(connect,delay);delay=Math.min(8000,delay*2);
 };
}
connect();
</script></body></html>)html";
}
} // namespace obs
