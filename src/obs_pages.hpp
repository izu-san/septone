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
--text:"Adwaita Sans","Noto Sans","Noto Sans CJK JP",system-ui,sans-serif;
font:21px/1.2 var(--text);font-variant-numeric:tabular-nums}
#ex,#delta,#rate,#combo,#progress{font-family:Oxanium,var(--text)}
section{position:absolute;left:1624px;width:280px;background:#131321;
padding:0 14px;overflow:hidden}
header,.pair{display:flex;align-items:center;justify-content:space-between}
header,small,th{font-weight:650;font-size:17px;color:#c4c2dc}
strong{color:#bbaeff}
#song{top:16px;height:272px;background:linear-gradient(155deg,#25213d,#131321 82%)}
#mark{position:absolute;right:22px;top:0;height:190px;display:flex;align-items:center;
gap:8px;transform:skewX(-12deg);opacity:.075}
#mark i{width:14px}
#identity{position:relative;height:192px;display:flex;flex-direction:column;
justify-content:center;gap:5px}
h1{margin:0;font-size:40px;line-height:1.08;letter-spacing:-.7px;
text-wrap:balance;display:-webkit-box;-webkit-line-clamp:3;
-webkit-box-orient:vertical;overflow:hidden;flex:none}
#subtitle,#artist,#meta span,#level,#option{white-space:nowrap;overflow:hidden;
text-overflow:ellipsis}
#artist{color:#d0cee5;font-size:20px}
#subtitle{font-size:21px;font-weight:700;color:#c1b2ff}
#identity :empty{display:none}
#chart{border-top:1px solid #393650;padding-top:8px;font-size:20px}
#chart .pair{min-height:25px;gap:5px}
#level{font-weight:750;color:#c1b2ff}
#option{font-size:17px;flex:none}
#options[hidden]+#meta{height:51px}
#meta{margin-top:3px;font-size:17px;color:#d0cee5}
#score{top:288px;height:340px}
#score header,#past header{border-top:2px solid #484162;padding-top:12px;font-size:19px}
#rate{font-size:23px}
#ex{font-weight:750;letter-spacing:-.025em;line-height:1.08;height:101px;
display:flex;align-items:center;justify-content:flex-end}
#pace{height:58px;border-bottom:1px solid #393650}
#delta{font-size:40px;font-weight:700;letter-spacing:-.5px}
#delta.ahead{color:#65ecda}
#delta.behind{color:#ff998e}
#chain{height:54px}
#combo{font-size:28px}
#life{font-size:19px;margin-top:6px}
#track{height:19px;background:#34324a;margin-top:8px;position:relative}
#fill{height:100%;background:#a998ff}
#border{position:absolute;top:-4px;height:27px;width:3px;background:#fff;
transform:translateX(-100%)}
#judges{top:628px;height:288px;padding-bottom:12px}
.judge{height:46px;display:grid;grid-template-columns:86px 1fr 76px;align-items:center}
.judge b{font-size:18px}
.judge span{text-align:right;font-size:23px;font-weight:650}
.judge div{background:#313144;height:8px}
.judge i{height:100%;display:block}
#input{left:1464px;top:924px;width:440px;height:140px;padding:0}
#platter{position:absolute;left:15px;top:10px;width:120px;height:120px;border-radius:50%;
display:grid;place-items:center;background:repeating-conic-gradient(#aaaac3 0 2deg,
#282344 2deg 8deg);border:4px solid #403f57;box-shadow:0 3px 0 #10101d}
#platter:before{content:"";position:absolute;inset:6px;border-radius:50%;
background:repeating-radial-gradient(#10101d 0 4px,#222233 4px 6px)}
#platter:after{content:"";position:absolute;inset:18px;border-radius:50%;
background:radial-gradient(circle,#10101d 4px,#9995bd 5px,#514a77 21px,transparent 22px)}
#platter.down{border-color:#65ecda;background:#65ecda;box-shadow:0 0 14px #65ecda66}
#platter.down:after{border:5px solid transparent;border-top-color:#65ecda;
animation:turn .7s linear infinite}
#platter.reverse:after{animation-direction:reverse}
@keyframes turn{to{transform:rotate(360deg)}}
.key{position:absolute;width:54px;height:54px;border-radius:5px;
background:linear-gradient(#fafaff,#d9d7ee);border:2px solid #fff;box-shadow:0 4px 0 #77758a}
.key{display:grid;place-content:center;text-align:center;font:bold 22px/1 var(--text);
font-variant-numeric:tabular-nums;color:#151520}
.key:not(:empty):after{content:"ms";font-size:15px;font-weight:600}
.key:nth-child(even){color:#f5f4ff;background:linear-gradient(#403e55,#242334);border-color:#57536d;
box-shadow:0 4px 0 #10101d}
.key.down{color:#10101d;background:#65ecda;border-color:#a1fff2;
transform:translateY(3px);box-shadow:0 1px 0 #39a89a,0 0 14px #65ecda66}
#timeline{top:924px;left:16px;width:1448px;height:140px;display:flex;
align-items:center;justify-content:space-between;padding:0 18px}
#timeline aside{width:200px}
#progress{font-size:34px;font-weight:750}
#duration{color:#c4c2dc;font-size:20px}
#peak,#legend{font-size:17px;margin-top:5px}
#legend{color:#ffcf84}
#legend:before{content:"";display:inline-block;width:28px;height:3px;
vertical-align:middle;background:currentColor;margin-right:9px}
#layout{position:absolute;left:134px;top:646px;padding:4px;background:#191927;
display:flex;gap:4px;border-radius:5px}
#layout:empty{display:none}
#layout b{width:36px;height:36px;background:#d9d7ee;color:#10101d;text-align:center;
font:bold 24px/36px var(--text);border-radius:3px}
#layout b.even{background:#403f57;color:#fff}
#past{top:288px;height:628px}
#summary{font-size:19px;color:#c4c2dc;margin:10px 0}
#scores{display:block;margin-bottom:9px}
table{width:100%;border-collapse:collapse;table-layout:fixed;text-align:right}
th,td{font-size:16px;white-space:nowrap;height:46px;border-bottom:1px solid #313144;padding:0}
th{font-size:16px;height:27px}
td:first-child,th:first-child{text-align:left}
th:first-child{width:78px}
th:nth-child(2){width:65px}
th:nth-child(4){width:47px}
td small{display:block;font-size:15px;font-weight:500;color:#bdbbd4}
td:not(:first-child){font-weight:650}
tbody tr:first-child{background:#26233e;color:#e0d9ff}
</style><body class=")html") +
           (history ? "history" : "live") + R"html(">
<section id="song" hidden>
<div id="mark" aria-hidden="true"></div>
<div id="identity"><h1 id="title"></h1><div id="subtitle"></div><div id="artist"></div></div>
<div id="chart">
<div class="pair" id="options"><span id="level"></span><b id="option"></b></div>
<div class="pair" id="meta"><span id="tempo"></span><span id="notes"></span></div>
</div></section>
<div id="live" hidden>
<section id="score">
<header>EX SCORE<strong id="rate"></strong></header><div id="ex"></div>
<div id="pace" class="pair"><small>vs Best</small><b id="delta"></b></div>
<div id="chain" class="pair"><small id="comboLabel"></small><b id="combo"></b></div>
<div class="pair" id="life"><span id="gauge"></span><b id="percent"></b></div>
<div id="track"><div id="fill"></div><div id="border"></div></div>
</section>
<section id="judges"></section>
<section id="input"><div id="platter"></div><div id="keys"></div></section>
<section id="timeline"><aside>
<div><span id="progress"></span> <span id="duration"></span></div>
<div id="peak"></div><div id="legend">EX vs Best</div></aside>
<canvas id="plot" width="1200" height="108"></canvas></section>
<div id="layout"></div>
</div>
<section id="past" hidden>
<header>History<strong id="total"></strong></header>
<div id="summary" class="pair"></div>
<div id="records" hidden><canvas id="scores" width="252" height="176"></canvas>
<table><thead><tr><th>Date</th><th>Clear</th><th>EX</th><th>BP</th></tr></thead>
<tbody id="rows"></tbody></table></div>
</section>
<script>
const historyPage=document.body.className==='history';
const textFace=getComputedStyle(document.body).fontFamily;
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
 const w=ctx.canvas.width,h=ctx.canvas.height;
 const x=t=>Math.min(w-3,Math.max(0,w*t/Math.max(1,n)));
 const pos=x(l.timeMs/1000);
 const width=Math.max(1,w/Math.max(1,n)-1);
 ctx.clearRect(0,0,w,h);
 ctx.fillStyle='#313144';
 ctx.fillRect(0,h-1,w,1);
 bins.forEach((count,index)=>{
  let y=h;
  ctx.fillStyle='#514c6b';
  ctx.fillRect(x(index),y,width,-h*count/peak);
  l.judgeSec[index]?.forEach((v,i)=>{
   const height=h*v/peak;
   ctx.fillStyle=colors[i];
   ctx.fillRect(x(index),y,width,-height);
   y-=height;
  });
 });
 function trace(color,width){
  ctx.lineWidth=width+4;ctx.strokeStyle='#131321';ctx.stroke();
  ctx.lineWidth=width;ctx.strokeStyle=color;ctx.stroke();
 }
 if(l.diffs.length){
  let scale=10;
  for(let i=1;i<l.diffs.length;i+=2)scale=Math.max(scale,Math.abs(l.diffs[i]));
  ctx.setLineDash([8,8]);
  ctx.beginPath();ctx.moveTo(0,h/2);ctx.lineTo(w,h/2);
  trace('#c4c2dc',2);ctx.setLineDash([]);
  ctx.beginPath();
  for(let i=0;i<l.diffs.length;i+=2)ctx.lineTo(x(l.diffs[i]),h/2-50*l.diffs[i+1]/scale);
  trace('#ffcf84',3);
 }
 ctx.fillStyle='#131321';ctx.fillRect(pos-2,0,7,h);
 ctx.fillStyle='#fff';ctx.fillRect(pos,0,3,h);
 text('peak',l.peakDensity+' notes/s peak');
 text('progress',clock(Math.min(n,Math.max(0,l.timeMs/1000))));
 text('duration','/ '+clock(n));
 el('legend').hidden=!l.diffs.length;
}
function trend(values,title,color,y){
 const ctx=el('scores').getContext('2d');
 const high=Math.max(...values),low=Math.min(...values);
 ctx.fillStyle=color;ctx.font='bold 17px '+textFace;ctx.textAlign='left';
 ctx.fillText(title,0,y+16);ctx.textAlign='right';ctx.fillText(values.at(-1),252,y+16);
 ctx.fillStyle='#aaaac3';ctx.font='15px '+textFace;
 ctx.fillText(high,48,y+37,48);
 if(low!==high)ctx.fillText(low,48,y+78,48);
 const points=values.map((v,i)=>[values.length===1?152:54+192*i/(values.length-1),
  y+53+(high===low?0:22-44*(v-low)/(high-low))]);
 ctx.fillStyle='#343148';
 for(const offset of [31,75])ctx.fillRect(54,y+offset,192,1);
 ctx.beginPath();ctx.strokeStyle=color;ctx.lineWidth=2.5;
 for(const point of points)ctx.lineTo(...point);
 ctx.stroke();ctx.fillStyle=color;
 if(points.length<36){
  for(const point of points){ctx.beginPath();ctx.arc(...point,2,0,7);ctx.fill();}
 }
 ctx.beginPath();ctx.arc(...points.at(-1),4.5,0,7);ctx.fill();
}
function drawHistory(plays){
 el('records').hidden=!plays.length;
 text('total',plays.length+' '+(plays.length===1?'play':'plays'));
 text('summary',plays.length?'Best EX':'No saved plays');
 if(!plays.length)return;
 part(el('summary'),'b',Math.max(...plays.map(p=>p.exscore)));
 el('scores').getContext('2d').clearRect(0,0,252,176);
 trend(plays.map(p=>p.exscore),'EX SCORE','#65ecda',0);
 trend(plays.map(p=>p.minbp),'MIN BP','#ffab97',88);
 el('rows').replaceChildren();
 for(const p of plays.slice(-7).reverse()){
  const row=el('rows').insertRow();
  const d=new Date(p.date*1000);
  const stamp=[d.getFullYear(),d.getMonth()+1,d.getDate()].map(v=>String(v).padStart(2,'0'));
  const date=row.insertCell();
  date.colSpan=2;
  const info=part(date,'div');info.className='pair';
  part(info,'span',stamp.join('/').slice(2));
  part(info,'span',lamps[p.clear]);
  part(date,'small',p.randomOption);
  for(const v of [p.exscore,p.minbp])row.insertCell().textContent=v;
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
 refresh();
}
const buttons=Array.from({length:7},(_,i)=>{
 const cell=part(el('keys'),'div');
 cell.className='key';
 cell.style.left=(166+34*i)+'px';
 cell.style.top=(i%2?10:73)+'px';
 return cell;
});
function light(control,down){
 if(control.classList.contains('down')===down)return;
 control.classList.toggle('down',down);
 control.glow?.cancel();
 if(!down)control.glow=control.animate([{offset:0,boxShadow:'0 0 14px 3px #65ecda'}],80);
}
function keys(data){
 if(historyPage)return;
 const input=data.keys||[];
 buttons.forEach((cell,i)=>{
  const [,held,mean]=input[i]||[];
  light(cell,held>=0);
  const value=mean>=0?String(mean):'';
  if(cell.textContent===value)return;
  cell.textContent=value;
  cell.style.fontSize=Math.min(22,68/(value.length||1))+'px';
 });
 const reverse=input[8]?.[1]>=0;
 light(el('platter'),input[7]?.[1]>=0||reverse);
 el('platter').classList.toggle('reverse',reverse);
}
function play(l,data){
 const ex=data.score?.exscore??l.exscore;
 text('ex',ex);
 el('ex').style.fontSize=Math.min(92,380/String(ex).length)+'px';
 text('rate',l.totalNotes?(ex*50/l.totalNotes).toFixed(2)+'%':'');
 text('comboLabel',data.score?'Max combo':'Combo');
 text('combo',data.score?.combo??l.combo);
 const diff=ex-l.bestNow;
 text('delta',l.best?signed(diff):'—');
 el('delta').className=!l.best||!diff?'':diff>0?'ahead':'behind';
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
const spectrum=['#65ecda','#5edcff','#629bff','#9989ff','#c586ff','#f08dca','#ffab97'];
[11,19,30,24,14,22,10].forEach((height,i)=>{
 const bar=part(el('mark'),'i');
 bar.style.background=spectrum[i];bar.style.height=height*6+'px';
});
function songInfo(song,live){
 const title=el('title');
 if(title.textContent!==(song.title||'')){
  title.textContent=song.title||'';
  for(const size of [40,34,28]){
   title.style.fontSize=size+'px';
   title.style.overflowWrap=size===28?'anywhere':'normal';
   if(title.scrollWidth<=title.clientWidth&&title.scrollHeight<=116)break;
  }
 }
 text('subtitle',song.subtitle||'');
 text('artist',song.artist||'');
 text('level',live?live.tableLevel||(song.level!=null?'Level '+song.level:''):'');
 text('option',live?.randomOption||'');
 el('options').hidden=!el('level').textContent&&!el('option').textContent;
 const info=live||song;
 const min=info.bpmMin,max=info.bpmMax;
 const bpm=min!=null&&max!=null&&min!==max?min+'–'+max:min??max;
 const notes=info.totalNotes??info.notes;
 text('tempo',bpm!=null?bpm+' BPM':'');
 text('notes',notes!=null?notes+' notes':'');
}
function show(data){
 if(historyPage)return historyView(data);
 const playing=['PLAY','RESULT','COURSERESULT'].includes(data.state);
 const song=playing?data.song:data.state==='MUSICSELECT'?data.selectedSong:null;
 el('live').hidden=!playing;
 el('song').hidden=!song;
 if(song)songInfo(song,playing?data.live:null);
 if(playing)play(data.live,data);
}
let stale;
function connect(){
 source=new EventSource('/events');
 source.addEventListener('keys',e=>keys(JSON.parse(e.data)));
 source.onmessage=e=>{
  delay=500;
  clearTimeout(stale);
  stale=setTimeout(()=>show({}),1000);
  show(JSON.parse(e.data));
 };
 source.onerror=()=>{
  source.close();keys({});show({});
  setTimeout(connect,delay);delay=Math.min(8000,delay*2);
 };
}
connect();
</script></body></html>)html";
}
} // namespace obs
