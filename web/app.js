"use strict";
const $=id=>document.getElementById(id);
const groups=["Signal and tilt","Risk and exposure","Costs","Taxes","Run","Advanced"];
const leverage={"100/0":[100,0],"130/30":[130,30],"150/50":[150,50],"200/100":[200,100],"250/150":[250,150],"Custom":null};
let spec,defaults,dataset,config={},controls={},history=[],lastResult=null,lastJob=null,activeTab="Summary";
const files=["summary.json","equity_curve.csv","weights.csv","trades.csv","tax_ledger.csv","rebalance_log.csv","limits_check.csv"];
const pct=x=>x===null||x===undefined?"—":(x*100).toFixed(2)+"%";
const dollars=x=>Number(x).toLocaleString(undefined,{style:"currency",currency:"USD",maximumFractionDigits:0});
async function api(path,body){
  const res=await fetch(path,body===undefined?{}:{method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(body)});
  const data=await res.json();if(!res.ok)throw new Error(data.error||res.statusText);return data;
}
function showError(err){$("error").hidden=false;$("error").textContent=err.message||String(err);}
function hideError(){$("error").hidden=true;}
function section(name){const d=node("details",undefined,$("controls"));d.open=["Signal and tilt","Risk and exposure"].includes(name);node("summary",name,d);return d;}
function label(parent,id,text){const l=node("label",text,parent);l.htmlFor=id;return l;}
function options(parent,values,id,selected){
  const s=node("select",undefined,parent);s.id=id;
  for(const v of values){const o=node("option",String(v),s);o.value=v;}
  s.value=selected;return s;
}
function numeric(parent,id,ui,initial,slider){
  label(parent,id,ui.label);
  const container=slider?node("div",undefined,parent):parent;if(slider)container.className="linked";
  const field=node("input",undefined,container);field.type="number";field.id=id;
  field.min=ui.min;field.max=ui.max;field.step=ui.step;field.value=initial;
  if(slider){
    const range=node("input",undefined,container);range.type="range";range.min=ui.min;range.max=ui.max;range.step=ui.step;range.value=initial;
    range.setAttribute("aria-label",ui.label+" slider");container.insertBefore(range,field);
    range.addEventListener("input",()=>{field.value=range.value;refresh();});
    field.addEventListener("input",()=>{range.value=field.value;});
  }
  field.addEventListener("input",refresh);return field;
}
function buildForm(){
  $("controls").replaceChildren();controls={};
  for(const group of groups){
    const d=section(group);
    if(group==="Risk and exposure"){
      label(d,"leverage","Leverage preset (long / short)");const s=options(d,Object.keys(leverage),"leverage","130/30");
      s.addEventListener("change",()=>{if(leverage[s.value]){controls["exposure.long_max"].element.value=leverage[s.value][0];controls["exposure.short_max"].element.value=leverage[s.value][1];}refresh();});
    }
    if(group==="Run"){
      label(d,"firstDate","First trading date");const first=options(d,dataset.dates.slice(0,-1),"firstDate",dataset.dates[0]);
      numeric(d,"days",{label:"Simulation length (days)",min:Math.min(126,dataset.T),max:dataset.T,step:21},Math.min(504,dataset.T),false);
      first.addEventListener("change",()=>{const left=dataset.T-dataset.dates.indexOf(first.value);$("days").min=Math.min(126,left);$("days").max=left;$("days").value=Math.min(504,left);refresh();});
    }
    for(const [key,rule] of Object.entries(spec).sort((a,b)=>(a[1].ui?.order??999)-(b[1].ui?.order??999))){
      const ui=rule.ui;if(!ui||ui.group!==group)continue;
      const id="field_"+key,kind=ui.widget;
      if(kind==="weights"){
        node("p","Factor weights are normalized internally.",d).className="muted";
        const fields={};
        for(const name of dataset.signal_names) fields[name]=numeric(d,id+"_"+name,{label:name,min:0,max:1,step:.05},rule.default[name]??1/dataset.signal_names.length,true);
        controls[key]={kind,fields};continue;
      }
      if(kind==="checkbox"){
        const l=node("label",undefined,d);l.className="check";
        const element=node("input",undefined,l);element.type="checkbox";element.id=id;element.checked=rule.default;l.append(ui.label);
        element.addEventListener("change",refresh);controls[key]={kind,element};continue;
      }
      if(kind==="select"||kind==="radio"){
        label(d,id,ui.label);const element=options(d,ui.options||rule.choices,id,rule.default);
        element.addEventListener("change",refresh);controls[key]={kind,element};continue;
      }
      if(kind==="text"){
        label(d,id,ui.label);const element=node("input",undefined,d);element.id=id;element.type="text";
        element.addEventListener("input",refresh);controls[key]={kind,element};continue;
      }
      let enabled;
      if(kind==="optional"){
        const l=node("label",undefined,d);l.className="check";enabled=node("input",undefined,l);enabled.type="checkbox";l.append("Enable "+ui.label);
        enabled.addEventListener("change",refresh);
      }
      const element=numeric(d,id,ui,(rule.default??ui.enabled_value??.04)*(ui.mult||1),kind==="slider");
      controls[key]={kind,element,enabled,mult:ui.mult||1};
      if(key==="exposure.long_max"||key==="exposure.short_max")element.addEventListener("input",()=>{
        const pair=[Number(controls["exposure.long_max"].element.value),Number(controls["exposure.short_max"].element.value)];
        $("leverage").value=Object.keys(leverage).find(k=>leverage[k]&&pair.every((v,i)=>v===leverage[k][i]))||"Custom";
      });
    }
  }
  refresh();
}
function getConfig(){
  const result=structuredClone(defaults);
  for(const [key,c] of Object.entries(controls)){
    const [group,name]=key.split(".");let value;
    if(c.kind==="weights")value=Object.fromEntries(Object.entries(c.fields).map(([k,v])=>[k,Number(v.value)]));
    else if(c.kind==="checkbox")value=c.element.checked;
    else if(c.kind==="text")value=c.element.value||null;
    else if(c.kind==="select"||c.kind==="radio")value=spec[key].type==="integer"?Number(c.element.value):c.element.value;
    else if(c.kind==="optional"&&!c.enabled.checked)value=null;
    else value=Number((Number(c.element.value)/c.mult).toFixed(12)); // 23.8% is 0.238 exactly, as in a settings file
    result[group][name]=value;
  }
  result.run.start_date=$("firstDate").value;
  const start=dataset.dates.indexOf(result.run.start_date),len=Math.max(2,Math.min(Number($("days").value),dataset.T-start));
  result.run.end_date=dataset.dates[start+len-1];
  return result;
}
function refresh(){if(!dataset||!$("firstDate"))return;config=getConfig();$("configJson").textContent=JSON.stringify(config,null,2);}
async function loadData(){
  hideError();$("load").disabled=true;$("run").disabled=true;
  try{
    dataset=await api("/api/dataset",$("folder").value.trim()?{folder:$("folder").value.trim()}:{preset:$("preset").value,seed:Number($("seed").value)});
    $("datasetInfo").textContent=dataset.dataset_id+" · "+dataset.n+" assets · "+dataset.T+" trading dates";
    buildForm();$("run").disabled=false;
  }catch(e){showError(e);}finally{$("load").disabled=false;}
}
function saveConfig(){
  refresh();const a=document.createElement("a");a.href=URL.createObjectURL(new Blob([JSON.stringify(config,null,2)],{type:"application/json"}));a.download="config.json";a.click();URL.revokeObjectURL(a.href);
}
async function run(){
  hideError();refresh();$("run").disabled=true;$("load").disabled=true;$("progress").hidden=false;$("progress").value=0;
  try {
    const job=await api("/api/run",{dataset_id:dataset.dataset_id,config,also_agnostic:$("also").checked});
    while(true){
      const state=await api("/api/status?job="+encodeURIComponent(job.job_id));
      $("status").textContent=state.message;$("progress").value=state.progress;
      if(state.state==="error")throw new Error(state.error);
      if(state.state==="done")break;
      await new Promise(resolve=>setTimeout(resolve,400));
    }
    const result=await api("/api/result?job="+encodeURIComponent(job.job_id));
    lastResult=result;lastJob=job.job_id;
    const m=metrics(result);
    history.push({dataset:dataset.dataset_id,tilt:config.tilt.strength,long_max:config.exposure.long_max,short_max:config.exposure.short_max,tax_aversion:config.tax.aversion,after_tax_cagr:m.cagr_aftertax,tax_alpha:m.tax_alpha,net_loss:m.net_capital_loss_pct_final});
    history=history.slice(-5);render();
  }catch(e){showError(e);$("status").textContent="Backtest failed.";}
  finally{$("run").disabled=false;$("load").disabled=false;$("progress").hidden=true;}
}
function metrics(r){return r.summary.post_liquidation||r.summary.pre_liquidation;}
function chart(panel,title,columns,names,data,format){lineChart(panel,title,data.date,columns.map((c,i)=>({name:names[i],values:data[c]})),format);}
function render(){
  $("results").hidden=false;$("metrics").replaceChildren();const r=lastResult,m=metrics(r);
  for(const [label,key] of [["After-tax CAGR","cagr_aftertax"],["Tax alpha","tax_alpha"],["Tracking error","tracking_error_realized"],["Net capital loss","net_capital_loss_pct_final"]]){
    const card=node("div",undefined,$("metrics"));card.className="metric";node("span",label,card);node("strong",pct(m[key]),card);
  }
  const warnings=r.summary.warnings||[];$("warning").hidden=!warnings.length;$("warning").textContent=warnings.join(" | ");
  const tabs=["Summary","Equity","Tax","Weights & exposures","Rebalance log","Compare"];$("tabs").replaceChildren();
  for(const tab of tabs){const b=node("button",tab,$("tabs"));b.className=tab===activeTab?"active":"";b.setAttribute("aria-pressed",String(tab===activeTab));b.onclick=()=>{activeTab=tab;render();};}
  const panel=$("panel");panel.replaceChildren();node("h2",activeTab,panel);
  if(activeTab==="Summary"){
    table(panel,[{metric:"Pre-tax CAGR",portfolio:pct(m.cagr_pretax),benchmark:pct(m.cagr_bench_pretax),difference:pct(m.excess_pretax)},{metric:"After-tax CAGR",portfolio:pct(m.cagr_aftertax),benchmark:pct(m.cagr_bench_aftertax),difference:pct(m.excess_aftertax)}]);
    if(r.agnostic)node("p","Tax alpha difference vs tax-agnostic: "+pct(m.tax_alpha-metrics(r.agnostic).tax_alpha),panel);
    const dl=node("div",undefined,panel);dl.className="downloads";
    for(const name of files){const a=node("a",name,dl);a.href="/api/file?job="+encodeURIComponent(lastJob)+"&name="+name;}
    if(r.agnostic){node("h3","Tax-agnostic outputs",panel);const div=node("div",undefined,panel);div.className="downloads";for(const name of files){const a=node("a",name,div);a.href="/api/file?job="+encodeURIComponent(lastJob)+"&agnostic=1&name="+name;}}
    table(panel,Object.entries(m).map(([metric,value])=>({metric,value})));
  }else if(activeTab==="Equity"){
    chart(panel,"Portfolio and benchmark values",["nav_pre","after_tax_value","bench_pre","bench_after"],["Portfolio pre-tax","Portfolio after-tax","Benchmark pre-tax","Benchmark after-tax"],r.equity,dollars);
    chart(panel,"Tax account",["tax_account"],["Tax account"],r.equity,dollars);
  }else if(activeTab==="Tax"){
    const data=structuredClone(r.tax_ledger);
    for(const key of ["st_gain","lt_gain","st_loss","lt_loss"]){let s=0;data[key]=data[key].map(x=>s+=x);}
    chart(panel,"Cumulative realized gains and losses",["st_gain","lt_gain","st_loss","lt_loss"],["ST gains","LT gains","ST losses","LT losses"],data,dollars);
    chart(panel,"Net capital losses",["cum_net_capital_loss_pct"],["Net loss"],data,pct);
    bars(panel,[{label:"Total tax paid",value:m.tax_paid_total},{label:"Wash disallowed",value:m.wash_disallowed_total},{label:"Dividend tax",value:m.dividend_tax_total}]);
  }else if(activeTab==="Weights & exposures"){
    chart(panel,"Gross and net portfolio exposure",["long_weight","short_weight","net_weight"],["Long","Short","Net"],r.equity,pct);
    table(panel,[...r.weights_last].sort((a,b)=>b.weight-a.weight));
  }else if(activeTab==="Rebalance log")table(panel,columnsToRows(r.rebalance_log));
  else{
    table(panel,history);
    if(r.agnostic)lineChart(panel,"After-tax values",r.equity.date,[{name:"Tax-aware",values:r.equity.after_tax_value},{name:"Tax-agnostic",values:r.agnostic.equity.after_tax_value}],dollars);
  }
}
async function init(){
  try{const d=await api("/api/defaults");spec=d.controls;defaults=d.config;for(const name of d.presets){const o=node("option",name,$("preset"));o.value=name;}$("preset").value="small";await loadData();}
  catch(e){showError(e);}
}
$("controls").addEventListener("submit",e=>e.preventDefault());$("load").onclick=loadData;$("run").onclick=run;$("configDownload").onclick=saveConfig;init();
