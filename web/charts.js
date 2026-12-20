"use strict";
const palette=["#146a67","#2563a8","#667883","#ad6012","#70418a"];
function node(tag, text, parent) {
  const n=document.createElement(tag); if(text!==undefined) n.textContent=text;
  if(parent) parent.append(n); return n;
}
function pretty(x) {return typeof x==="number"?x.toLocaleString(undefined,{maximumFractionDigits:5}):x??"—";}
function table(parent,rows) {
  if(!rows.length){node("p","No rows to display.",parent);return;}
  const wrap=node("div",undefined,parent);wrap.className="table-wrap";
  const t=node("table",undefined,wrap),head=node("thead",undefined,t),hr=node("tr",undefined,head);
  const keys=Object.keys(rows[0]);
  keys.forEach(k=>node("th",k.replaceAll("_"," "),hr).scope="col");
  const b=node("tbody",undefined,t);
  for(const row of rows){
    const tr=node("tr",undefined,b);
    keys.forEach(k=>{const cell=node("td",pretty(row[k]),tr);if(typeof row[k]==="number")cell.className="number";});
  }
}
function columnsToRows(data){
  const keys=Object.keys(data);
  return keys.length?data[keys[0]].map((_,i)=>Object.fromEntries(keys.map(k=>[k,data[k][i]]))):[];
}
function lineChart(parent,title,dates,series,format=pretty){
  const card=node("section",undefined,parent);card.className="chart-card";
  node("h3",title,card);
  const legend=node("div",undefined,card);legend.className="legend";
  series.forEach((s,i)=>{const item=node("span",undefined,legend);const mark=node("i",undefined,item);mark.style.background=palette[i%palette.length];node("span",s.name,item);});
  const canvas=node("canvas",undefined,card);
  canvas.setAttribute("role","img");canvas.setAttribute("aria-label",title+"; use the table below for numeric values");
  const readout=node("p","Move the pointer over the chart to inspect daily values.",card);readout.className="muted";
  const values=series.flatMap(s=>s.values.filter(Number.isFinite));
  if(!values.length)return;
  let min=Math.min(...values),max=Math.max(...values);
  if(max===min){min-=Math.max(1,Math.abs(min)*.05);max+=Math.max(1,Math.abs(max)*.05);}
  let selected=null;
  function paint(){
    if(!canvas.isConnected)return;
    const width=Math.max(240,canvas.clientWidth),height=300,dpr=window.devicePixelRatio||1;
    canvas.width=width*dpr;canvas.height=height*dpr;
    const ctx=canvas.getContext("2d");ctx.scale(dpr,dpr);
    const m={l:82,r:50,t:12,b:30},pw=width-m.l-m.r,ph=height-m.t-m.b;
    const x=i=>m.l+pw*i/Math.max(1,dates.length-1), y=v=>m.t+ph*(max-v)/(max-min);
    ctx.font="12px Segoe UI, sans-serif";ctx.fillStyle="#405b67";ctx.strokeStyle="#dbe4e7";
    for(let i=0;i<=4;i++){const val=min+(max-min)*i/4,py=y(val);ctx.beginPath();ctx.moveTo(m.l,py);ctx.lineTo(width-m.r,py);ctx.stroke();ctx.textAlign="right";ctx.fillText(format(val),m.l-8,py+4);}
    ctx.textAlign="center";
    for(let i=0;i<Math.min(5,dates.length);i++){const idx=Math.round(i*(dates.length-1)/Math.max(1,Math.min(5,dates.length)-1));ctx.fillText(dates[idx],x(idx),height-9);}
    series.forEach((s,j)=>{ctx.strokeStyle=palette[j%palette.length];ctx.lineWidth=2;ctx.setLineDash(j===2||j===3?[5,3]:[]);ctx.beginPath();let began=false;s.values.forEach((v,i)=>{if(Number.isFinite(v)){if(!began){ctx.moveTo(x(i),y(v));began=true;}else ctx.lineTo(x(i),y(v));}});ctx.stroke();});
    ctx.setLineDash([]);
    if(selected!==null){ctx.strokeStyle="#647781";ctx.lineWidth=1;ctx.beginPath();ctx.moveTo(x(selected),m.t);ctx.lineTo(x(selected),height-m.b);ctx.stroke();}
  }
  canvas.addEventListener("pointermove",event=>{
    const rect=canvas.getBoundingClientRect();selected=Math.max(0,Math.min(dates.length-1,Math.round((event.clientX-rect.left-82)/(rect.width-132)*(dates.length-1))));
    readout.textContent=dates[selected]+" · "+series.map(s=>s.name+" "+format(s.values[selected])).join(" · ");paint();
  });
  canvas.addEventListener("pointerleave",()=>{selected=null;paint();});
  const observer=new ResizeObserver(()=>{if(canvas.isConnected)paint();else observer.disconnect();});
  observer.observe(canvas);requestAnimationFrame(paint);
  const d=node("details",undefined,card);node("summary","Chart data",d);
  table(d,dates.map((date,i)=>Object.assign({date},Object.fromEntries(series.map(s=>[s.name,s.values[i]])))));
}
function bars(parent,entries){
  const wrap=node("div",undefined,parent);
  const max=Math.max(1,...entries.map(e=>Math.abs(e.value)));
  for(const e of entries){
    const row=node("div",undefined,wrap);row.style.marginBottom="12px";
    node("b",e.label+": "+pretty(e.value),row);
    const bar=node("div",undefined,row);bar.style.cssText="height:9px;margin-top:5px;background:#146a67;border-radius:4px;width:"+Math.abs(e.value)/max*100+"%";
    bar.setAttribute("aria-hidden","true");
  }
}
