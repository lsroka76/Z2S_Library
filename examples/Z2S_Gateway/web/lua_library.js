// Lua tab: the list of saved scripts and the editor. index.html loads this
// file when the page has a #lua-lib box (z2s_lua_web_gui.cpp).
// One request at a time: a C6 has little memory for connections.
(()=>{
const box=document.getElementById("lua-lib");
if(!box||box.dataset.ready)return;
box.dataset.ready="1";
let list=null;      // last answer of /api/lua/scripts
let open=null;      // script in the editor: {id,name}, id 0 = running, not in the library
let saved="";       // its text as saved
let busy=false;

function el(tag,props,...kids){
  const e=Object.assign(document.createElement(tag),props||{});
  e.append(...kids);
  return e;
}
const kb=n=>n>=1048576?(n/1048576).toFixed(1)+" MB":n>=10240?Math.round(n/1024)+" KB":n+" B";
const bytes=t=>new TextEncoder().encode(t).length;
function button(text,color,fn){
  const b=el("button",{type:"button",className:"z2s-btn "+color,textContent:text});
  b.style.cssText="width:auto;height:28px;padding:0 9px";
  b.onclick=()=>run(fn);
  return b;
}

const rows=el("div"),info=el("div"),listMsg=el("div"),title=el("div"),edMsg=el("span");
const area=el("textarea",{rows:24,spellcheck:false,
  placeholder:"Click Edit next to a script, or write a new one here."});
rows.style.cssText="display:flex;flex-direction:column;gap:6px";
info.style.cssText="color:var(--muted);margin:8px 0";
listMsg.style.cssText="white-space:pre-wrap;color:var(--bad);margin:4px 0";
title.style.cssText="font-weight:700;margin:14px 0 6px";
edMsg.style.cssText="font:12px monospace;white-space:pre-wrap";
const bar=el("div",{},
  button("Save","",()=>save(false)),
  button("Save & Run","emerald",()=>save(true)),edMsg);
bar.style.cssText="display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin-top:8px";
// own CA certificates, loaded when the box is opened for the first time
const caArea=el("textarea",{rows:8,spellcheck:false,
  placeholder:"-----BEGIN CERTIFICATE-----"});
const caMsg=el("span"),caFile=el("input",{type:"file",accept:".pem,.crt,.cer"});
const caBar=el("div",{},button("Save CA","",()=>caArea.value.trim()?saveCa(caArea.value):(caMsg.textContent="Paste a certificate first")),
  button("Remove","alizarin",()=>confirm("Remove your CA certificates?")&&saveCa("")),caFile,caMsg);
caBar.style.cssText=bar.style.cssText;
caMsg.style.cssText=edMsg.style.cssText;
const ca=el("details",{},el("summary",{textContent:"HTTPS: your own CA certificate"}),
  el("p",{textContent:"For z2s.http requests with verify = true. The common public CAs are built in. "+
    "Add your own only for a server whose certificate you signed yourself, for example at home. "+
    "PEM text, up to 4 KB."}),caArea,caBar);
ca.style.marginTop="16px";
ca.ontoggle=()=>{if(ca.open&&!ca.dataset.ready)run(loadCa);};
caFile.onchange=async()=>{
  const f=caFile.files[0];
  if(f)caArea.value=await f.text();
  caFile.value="";
};
// keys for z2s.http: the gateway lists names and hosts, never a value
const keyRows=el("div"),keyMsg=el("span");
const field=(label,props)=>{
  const i=el("input",{type:"text",autocomplete:"off",spellcheck:false,...props});
  i.style.cssText="width:100%";
  const l=el("label",{},label,i);
  l.style.cssText="flex:1 1 180px";
  return [l,i];
};
const [keyNameBox,keyName]=field("Name",{maxLength:24,placeholder:"supla"});
const [keyHostBox,keyHost]=field("Host",{maxLength:63,placeholder:"svr1.supla.org"});
const [keyValueBox,keyValue]=field("Key or token",{type:"password",autocomplete:"new-password",maxLength:512});
const keyFields=el("div",{},keyNameBox,keyHostBox,keyValueBox);
const keyBar=el("div",{},button("Save key","",saveKey),keyMsg);
keyFields.style.cssText=keyBar.style.cssText=bar.style.cssText;
keyMsg.style.cssText=edMsg.style.cssText;
const keys=el("details",{},el("summary",{textContent:"HTTPS: stored keys and tokens"}),
  el("p",{textContent:"A script writes {{name}} in a header or in the URL of z2s.http (S3: also in the body), and the gateway puts the key in. "+
    "A key is only sent to its host, after the certificate check. It is never shown again. "+
    "It is not encrypted in the gateway's memory: a partition backup contains it."}),
  keyRows,keyFields,keyBar);
keys.style.marginTop="16px";
keys.ontoggle=()=>{if(keys.open&&!keys.dataset.ready)run(loadKeys);};
<!--Z2S:S3_ONLY-->
// the script to go back to when nobody uses the display; only with a display
const mainSel=el("select"),mainMin=el("input",{type:"number",min:0,max:1440}),mainBar=el("div");
mainBar.append("Main script:",mainSel,"start it again after",mainMin,
  "minutes without a touch of the display (0 = never)",button("Save","",saveMain));
mainBar.style.cssText=bar.style.cssText+";display:none";
mainSel.style.cssText="width:auto;max-width:100%";
mainMin.style.cssText="width:80px";
mainSel.onchange=mainMin.oninput=()=>{mainBar.dataset.edited="1";};
<!--Z2S:END_S3_ONLY-->
const formBox=el("div");
formBox.style.cssText="display:none;margin:10px 0;padding:10px 12px;border-radius:4px;background:var(--shade);border-left:3px solid var(--accent)";
box.replaceChildren(rows,info,listMsg,title,area,bar,keys,ca);
<!--Z2S:C6_ONLY-->
listMsg.after(formBox);
<!--Z2S:END_C6_ONLY-->
<!--Z2S:S3_ONLY-->
listMsg.after(formBox,mainBar);
<!--Z2S:END_S3_ONLY-->
box.style.textAlign="left";

const changed=()=>area.value!==saved;
const mayDrop=()=>!changed()||confirm("The text in the editor is not saved. Discard it?");
function showTitle(){
  title.textContent=(open?"Editor: "+open.name:"Editor: new script")+(changed()?" *":"");
}
function setEditor(script,text){
  open=script;
  area.value=text;
  saved=area.value;      // as the browser keeps it (line ends)
  edMsg.textContent=bytes(saved)+" B";
  showTitle();
}
area.oninput=()=>{
  const n=bytes(area.value),max=list?list.max:0;
  edMsg.textContent=n+(max?" / "+max:"")+" B"+(max&&n>max?" - too long":"");
  showTitle();
};
// as before the library: a click into the empty editor loads the running script
area.onfocus=()=>{
  if(open||area.value||!list||busy)return;
  const a=list.scripts.find(s=>s.active);
  if(a)run(()=>edit(a));
};
window.addEventListener("beforeunload",e=>{if(changed())e.preventDefault();});

async function run(fn){
  if(busy)return;
  busy=true;
  box.querySelectorAll("button").forEach(b=>b.disabled=true);
  try{await fn();}
  catch(e){listMsg.textContent=e.message||"No answer from the gateway";}
  busy=false;
  box.querySelectorAll("button").forEach(b=>b.disabled=false);
}
async function call(url,opt){
  const r=await fetch(url,opt);
  if(needsLogin(r))throw new Error("Log in again");
  return r;
}
async function refresh(){
  const r=await call("/api/lua/scripts",{cache:"no-store"});
  if(!r.ok)throw new Error(await r.text());
  list=await r.json();
  draw();
}
const wait=ms=>new Promise(ok=>setTimeout(ok,ms));
// the script starts a moment after the answer: ask again for its state
async function refreshAfterStart(){await refresh();await wait(1500);await refresh();}

function draw(){
  const all=list.scripts.map(s=>({...s}));
  if(list.other)all.unshift({id:0,name:"(not in the library)",size:list.other,active:1});
<!--Z2S:S3_ONLY-->
  if(list.other)all[0].data=list.otherdata;
<!--Z2S:END_S3_ONLY-->
  listMsg.textContent="";
  if(list.note)listMsg.textContent="Not running - "+list.note;
  rows.replaceChildren(...all.map(s=>{
    const name=el("b",{textContent:s.name});
    name.style.cssText="overflow-wrap:anywhere";
    const state=el("span");
    let t=kb(s.size),color="var(--muted)";
    if(s.damaged){t="damaged";color="var(--bad)";}
    else if(s.active||s.merged){
      t+=" - "+(s.failed?"not running":list.state.toLowerCase())+(s.merged?", merged":"")+
        (s.newer?" (an older version, "+(s.merged?"Restart":"Run")+" starts the saved one)":"");
      color=s.failed?"var(--bad)":list.state==="RUNNING"?"var(--ok)":list.state==="STOPPED"?"var(--warn)":"var(--bad)";
      if(s.active&&list.error&&list.state!=="RUNNING")listMsg.textContent=s.name+": "+list.error;
    }
<!--Z2S:S3_ONLY-->
    if(s.data)t+=" - "+kb(s.data)+" of stored data";
<!--Z2S:END_S3_ONLY-->
    state.textContent=t;
    state.style.cssText="font-size:12px;color:"+color;
    const text=el("div",{},name,el("br"),state);
    text.style.cssText="flex:1 1 180px;min-width:0";
    const row=el("div",{},text);
    if(!s.damaged){
      if(s.id)row.append(button(s.merged?"Restart all":s.active?"Restart":"Run","emerald",()=>start(s)));
      if(s.id&&!s.active&&!s.merged&&list.state==="RUNNING")
        row.append(button("Merge & Run","emerald",()=>merge(s)));
    }
    if(s.merged)row.append(button("Unmerge & Stop","",()=>unmerge(s)));
    if(s.settings&&s.id&&!s.damaged)row.append(button("Settings","",()=>settings(s)));
    if(!s.damaged){
      row.append(button("Edit","",()=>mayDrop()&&edit(s)));
      if(s.id)row.append(button("Rename","",()=>rename(s)));
      row.append(button(s.id?"Copy":"Add to library","",()=>copy(s)));
    }
<!--Z2S:S3_ONLY-->
    if(s.data)row.append(button("Clear data","",()=>clearData(s)));
<!--Z2S:END_S3_ONLY-->
    row.append(button("Delete","alizarin",()=>remove(s)));
    row.style.cssText="display:flex;flex-wrap:wrap;gap:6px;align-items:center;padding:6px 8px;"+
      "border-radius:4px;background:var(--shade);border-left:3px solid "+(s.active||s.merged?color:"transparent");
    return row;
  }));
  if(!all.length)rows.textContent="No scripts yet.";
  const add=button("New script","",()=>{if(mayDrop()){setEditor(null,"");area.focus();}});
  info.replaceChildren(add," "+list.scripts.length+" of "+list.slots+" scripts, "+kb(list.free)+
    " free ("+kb(list.reserve)+" of it stays reserved for the gateway)");
<!--Z2S:S3_ONLY-->
  if(list.main!==undefined&&!mainBar.dataset.edited){
    mainBar.style.display="flex";
    mainSel.replaceChildren(new Option("(none)",0),...list.scripts.map(s=>new Option(s.name,s.id)));
    mainSel.value=list.main;
    mainMin.value=list.back;
  }
<!--Z2S:END_S3_ONLY-->
}

async function action(what,s,name){
  const r=await call("/api/lua/scripts?do="+what+"&id="+s.id+
    (name===undefined?"":"&name="+encodeURIComponent(name)),{method:"POST"});
  const t=await r.text();
  if(!r.ok){
    await refresh().catch(()=>{});
    throw new Error(s.name+": "+t);
  }
}
// free name for a prompt: "Weather 2", "Weather 3" ...
function freeName(base){
  const taken=new Set(list.scripts.map(s=>s.name));
  base=base.replace(/ \d+$/,"");
  if(!taken.has(base))return base;
  let n=2;
  while(taken.has(base+" "+n))n++;
  return base+" "+n;
}
function askName(text,value){
  const n=prompt(text+" (up to 31 characters, letters like \u0105 or \u017c count as 2)",value);
  return n===null?null:n.trim();
}
async function edit(s){
  edMsg.textContent="Loading...";
  const r=await call("/api/lua/script"+(s.id?"?id="+s.id:""),{cache:"no-store"});
  const t=await r.text();
  if(!r.ok){edMsg.textContent="";throw new Error(s.name+": "+t);}
  setEditor({id:s.id,name:s.name},t);
}
async function start(s){
  if(open&&open.id===s.id&&changed()&&
     !confirm("The changes in the editor are not saved. Start the saved version?"))return;
  if(!mayReplace(s.id))return;
  await action("run",s);
  await refreshAfterStart();
}
// Run stops all other scripts
const mayReplace=id=>{
  const set=list?list.scripts.filter(x=>x.merged):[];
  return !set.length||set.some(x=>x.id===id)||
    confirm("This stops the "+set.length+" merged scripts and runs only this one. Go on?\n\nMerge & Run adds it to them.");
};
async function merge(s){
  if(open&&open.id===s.id&&changed()&&
     !confirm("The changes in the editor are not saved. Start the saved version?"))return;
  await action("merge",s);
  await refreshAfterStart();
}
<!--Z2S:S3_ONLY-->
async function saveMain(){
  const min=Number(mainMin.value);
  if(!Number.isInteger(min)||min<0||min>1440)throw new Error("Minutes: 0 to 1440");
  await action("main&min="+min,{id:mainSel.value,name:"Main script"});
  delete mainBar.dataset.edited;
  await refresh();
}
<!--Z2S:END_S3_ONLY-->
async function unmerge(s){
  await action("unmerge",s);
  await refreshAfterStart();
}
async function rename(s){
  const n=askName("New name",s.name);
  if(!n||n===s.name)return;
  await action("rename",s,n);
  if(open&&open.id===s.id){open.name=n;showTitle();}
  await refresh();
}
async function copy(s){
  const n=askName(s.id?"Name of the copy":"Name in the library",freeName(s.id?s.name:"My script"));
  if(!n)return;
  await action("copy",s,n);
  await refresh();
  if(!s.id&&open&&open.id===0){      // the editor goes on with the library entry
    const a=list.scripts.find(x=>x.name===n);
    if(a){open={id:a.id,name:n};showTitle();}
  }
}
<!--Z2S:S3_ONLY-->
async function clearData(s){
  if(!confirm("Delete the values that \""+s.name+"\" stored with z2s.storage?"+
    (s.active||s.merged?"\n\nThe script goes on with the values in its variables. Restart it to start without them.":"")))return;
  await action("cleardata",s);
  await refresh();
}
<!--Z2S:END_S3_ONLY-->
// --- settings of a script: a form for the fields in its z2s.settings{...} ---
// The fields are read from the saved text, so the script doesn't have to run.
// Plain values only: a field list with calculated values can't be read.
function luaFields(src){
  let i=0;
  const fail=m=>{throw new Error("z2s.settings, line "+src.slice(0,i).split("\n").length+": "+m);};
  const take=re=>{re.lastIndex=i;const m=re.exec(src);if(m)i=re.lastIndex;return m;};
  const long=()=>{                     // [[text]] or [==[text]==]
    const m=take(/\[(=*)\[\r?\n?/y);
    if(!m)return null;
    const from=i,end=src.indexOf("]"+m[1]+"]",i);
    i=end<0?src.length:end+m[1].length+2;
    return src.slice(from,end<0?src.length:end);
  };
  const space=()=>{                    // and comments
    for(;;){
      take(/\s+/y);
      if(!take(/--/y))return;
      if(long()===null)take(/[^\n]*/y);
    }
  };
  const quoted=()=>{
    const m=take(/"((?:\\[\s\S]|[^"\\\n])*)"|'((?:\\[\s\S]|[^'\\\n])*)'/y);
    return m?m[1]??m[2]:null;
  };
  const PLAIN="only plain values here: texts, numbers, true, false and lists";
  function value(){
    space();
    let v;
    const q=quoted();
    if(q!==null){
      v=q.replace(/\\([\s\S])/g,(_,c)=>({n:"\n",t:"\t"})[c]??(/\w/.test(c)?fail("\\"+c+" is not supported, write the letter itself"):c));
    }else if((v=long())===null){
      let m;
      if(src[i]==="{")v=table();
      else if((m=take(/(-?)\s*(0x[\da-f]+|(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?)/iy)))v=Number(m[2])*(m[1]?-1:1);
      else if((m=take(/(true|false|nil)\b/y)))v={true:true,false:false}[m[1]];
      else fail(PLAIN);
    }
    space();
    if(!/[,;}\])]/.test(src[i]||""))fail(PLAIN);
    return v;
  }
  function table(){
    const t={list:[],map:{}};
    i++;
    for(;;){
      space();
      if(take(/\}/y))return t;
      if(i>=src.length)fail("} is missing");
      let m=take(/([A-Za-z_]\w*)\s*=(?!=)/y),key=m&&m[1];
      if(!m&&(m=take(/\[\s*(?=["'])/y))){key=quoted();if(!take(/\s*\]\s*=/y))fail(PLAIN);}
      const v=value();
      if(!m)t.list.push(v);
      else if(v!==undefined)t.map[key]=v;
      take(/[,;]/y);
    }
  }
<!--Z2S:C6_ONLY-->
  // settings already saved: --[==[z2s.settings({fields})]==]{values}
  const w=/--\[==\[(?=z2s\.settings\b)/.exec(src);
  if(w){
    const from=w.index,at=i=from+w[0].length;
    take(/z2s\.settings\s*\(?/y);
    space();
    if(src[i]!=="{")fail("the field list is missing");
    const list=table().list,end=src.indexOf("]==]",i);
    if(end<0)fail("]==] is missing");
    i=end+4;
    space();
    const values=src[i]==="{"?table().map:fail("the saved values are missing");
    return {list,values,call:src.slice(at,end),from,to:i};
  }
<!--Z2S:END_C6_ONLY-->
  while(space(),i<src.length){
    if(quoted()!==null||long()!==null)continue;
    const w=take(/[A-Za-z_][\w]*/y);
    if(!w){i++;continue;}
<!--Z2S:C6_ONLY-->
    const from=i-3;
<!--Z2S:END_C6_ONLY-->
    if(w[0]!=="z2s"||!take(/\s*\.\s*settings\b/y))continue;
    space();
    const bracket=take(/\(/y);
    space();
<!--Z2S:S3_ONLY-->
    if(src[i]==="{")return table().list.map(f=>f&&f.map?f.map:{});
<!--Z2S:END_S3_ONLY-->
<!--Z2S:C6_ONLY-->
    if(src[i]==="{"){
      const list=table().list;
      if(bracket){space();take(/\)/y);}
      return {list,values:{},call:src.slice(from,i),from,to:i};
    }
<!--Z2S:END_C6_ONLY-->
    if(bracket)fail("write the fields directly in the call: z2s.settings{ ... }");
  }
  return null;
}
<!--Z2S:C6_ONLY-->
// The script's text with new values. A C6 keeps them in the text: the field list
// becomes a comment, and the gateway sees only a plain table. No line is added.
function withValues(src,pairs){
  if(src.call.includes("]==]"))throw new Error("]==] is not possible in the field list");
  const lua=v=>Array.isArray(v)?"{"+v+"}":typeof v==="string"?'"'+v.replace(/["\\]/g,"\\$&").replace(/\n/g,"\\n")+'"':String(v);
  return src.text.slice(0,src.from)+"--[==["+src.call+"]==]{"+
    pairs.filter(([,v])=>v!==undefined).map(([k,v])=>'["'+k+'"]='+lua(v)).join(", ")+"}"+src.text.slice(src.to);
}
<!--Z2S:END_C6_ONLY-->
// kinds and styles of z2s_channel_snapshot.h
const KINDS={relay:c=>c.kind===1,light:c=>(c.kind>=8&&c.kind<=10)||(c.kind===1&&c.style===1),valve:c=>c.kind===2,
  sensor:c=>c.kind===3,thermometer:c=>c.kind===4||c.kind===5,humidity:c=>c.kind===5,pressure:c=>c.kind===6,
  measurement:c=>c.kind===7,dimmer:c=>c.kind===8||c.kind===10,rgb:c=>c.kind===9||c.kind===10,
  shutter:c=>c.kind===11,thermostat:c=>c.kind===12,energy:c=>c.kind===13};
const own=(o,k)=>Object.prototype.hasOwnProperty.call(o,k)?o[k]:undefined;
const chName=(channels,n)=>{
  const c=channels.find(x=>x.ch===n);
  return c?(c.name||"Channel")+" ("+n+")":"Channel "+n+" (not found)";
};
// one field: its elements, and get()/set() of its value; get() gives undefined
// when nothing was entered, and throws when it is wrong
function formField(f,channels){
  const input=props=>el("input",props);
  let node,get,set;
  const want=f.kind===undefined?[]:f.kind.list||[f.kind];
  const fits=channels.filter(c=>!want.length||want.some(k=>own(KINDS,k)?.(c)));
  if(f.type==="channel"){
    node=el("select");
    const fill=more=>node.replaceChildren(new Option(f.optional?"(none)":"(choose)",""),
      ...fits.map(c=>new Option(chName(channels,c.ch),c.ch)),...more.map(n=>new Option(chName(channels,n),n)));
    get=()=>node.value===""?undefined:Number(node.value);
    set=v=>{
      const n=Number.isInteger(v)?v:null;
      fill(n!==null&&!fits.some(c=>c.ch===n)?[n]:[]);
      node.value=n??"";
    };
  }else if(f.type==="channels"){
    node=el("div");
    node.style.cssText="max-height:190px;overflow-y:auto;border:1px solid var(--field-b);border-radius:4px;padding:4px 8px;background:var(--field)";
    get=()=>[...node.querySelectorAll("input:checked")].map(i=>Number(i.value));
    set=v=>{
      const on=Array.isArray(v)?v:[];
      const all=[...fits.map(c=>c.ch),...on.filter(n=>!fits.some(c=>c.ch===n))];
      node.replaceChildren(...all.map(n=>{
        const l=el("label",{},input({type:"checkbox",value:n,checked:on.includes(n)})," "+chName(channels,n));
        l.style.cssText="display:block;padding:3px 0";
        return l;
      }));
      if(!all.length)node.textContent="No channels of this kind.";
    };
  }else if(f.type==="number"){
    node=input({type:"number",step:f.step??"any"});
    if(f.min!==undefined)node.min=f.min;
    if(f.max!==undefined)node.max=f.max;
    get=()=>{
      if(node.validity.badInput)throw new Error("not a number");
      if(node.value==="")return undefined;
      const n=Number(node.value);
      if(n<f.min)throw new Error("at least "+f.min);
      if(n>f.max)throw new Error("at most "+f.max);
      return n;
    };
    set=v=>{node.value=typeof v==="number"?v:"";};
  }else if(f.type==="switch"){
    node=input({type:"checkbox"});
    get=()=>node.checked;
    set=v=>{node.checked=v===true;};
  }else if(f.type==="time"){
    node=input({type:"time"});
    node.style.cssText="height:34px;padding:4px 8px;border-radius:4px;background:var(--field);color:var(--strong);border:1px solid var(--field-b)";
    get=()=>node.value===""?undefined:node.value.slice(0,5);
    set=v=>{node.value=typeof v==="string"?v:"";};
  }else if(f.type==="text"){
    node=input({type:"text",maxLength:128,autocomplete:"off"});
    get=()=>{
      if(bytes(node.value)>128)throw new Error("too long, letters like \u0105 or \u017c count as 2");
      return node.value;
    };
    set=v=>{node.value=typeof v==="string"?v:"";};
  }else throw new Error("z2s.settings: this firmware doesn't know the type \""+f.type+"\"");
  return {node,get,set};
}
const defaultOf=f=>f.default&&f.default.list?f.default.list:f.default;
let form=null;         // the open one: {s,fields}
function closeForm(){form=null;formBox.replaceChildren();formBox.style.display="none";}
async function settings(s){
  closeForm();
  let r=await call("/api/lua/script?id="+s.id,{cache:"no-store"});
  const text=await r.text();
  if(!r.ok)throw new Error(s.name+": "+text);
  let list;
<!--Z2S:S3_ONLY-->
  try{list=luaFields(text);}catch(e){throw new Error(s.name+": "+e.message);}
<!--Z2S:END_S3_ONLY-->
<!--Z2S:C6_ONLY-->
  let src;
  try{src=luaFields(text);}catch(e){throw new Error(s.name+": "+e.message);}
  if(src){list=src.list.map(f=>f&&f.map?f.map:{});src.text=text;}
<!--Z2S:END_C6_ONLY-->
  if(!list||!list.length)throw new Error(s.name+": no z2s.settings{ ... } with fields in this script");
  const answer=async url=>{
    r=await call(url,{cache:"no-store"});
    if(!r.ok)throw new Error(s.name+": "+await r.text());
    return r.json();
  };
<!--Z2S:S3_ONLY-->
  const values=await answer("/api/lua/settings?id="+s.id),channels=(await answer("/api/lua/channels")).channels;
<!--Z2S:END_S3_ONLY-->
<!--Z2S:C6_ONLY-->
  const values=src.values,channels=(await answer("/api/lua/channels")).channels;
  for(const k in values)if(values[k].list)values[k]=values[k].list;
<!--Z2S:END_C6_ONLY-->
  const msg=el("span");
  msg.style.cssText=edMsg.style.cssText;
  const fields=list.map(f=>{
    const c=formField(f,channels),err=el("span"),label=el("span",{textContent:f.label||f.id});
    c.set(own(values,f.id)??defaultOf(f));
    err.style.cssText="color:var(--bad);font-size:12px";
    label.style.fontWeight="600";
    // a label around a list of check boxes would click the first one
    const box=el(f.type==="channels"?"div":"label",{},...(f.type==="switch"?[c.node," ",label]:[label,el("br"),c.node])," ",err);
    box.style.cssText="display:block;margin:10px 0";
    return {...c,f,err,box};
  });
<!--Z2S:S3_ONLY-->
  form={s,fields,msg};
<!--Z2S:END_S3_ONLY-->
<!--Z2S:C6_ONLY-->
  form={s,fields,msg,src};
<!--Z2S:END_C6_ONLY-->
  const head=el("div",{textContent:"Settings: "+s.name});
  head.style.cssText="font-weight:700";
  const buttons=el("div",{},button("Save settings","emerald",saveForm),
    button("Defaults","",()=>{fields.forEach(x=>x.set(defaultOf(x.f)));msg.textContent="Not saved yet";}),
    button("Close","",closeForm),msg);
  buttons.style.cssText=bar.style.cssText;
  formBox.replaceChildren(head,...fields.map(x=>x.box),buttons);
  formBox.style.display="block";
  formBox.scrollIntoView({block:"nearest"});
}
async function saveForm(){
  const values={};
  let bad=0;
  for(const x of form.fields){
    x.err.textContent="";
    try{
      const v=x.get();
      if(v===undefined||(Array.isArray(v)&&!v.length)){
        if(!x.f.optional)throw new Error(x.f.type.startsWith("channel")?"choose a channel":"enter a value");
      }
      if(v!==undefined)values[x.f.id]=v;
    }catch(e){bad++;x.err.textContent=e.message;}
  }
<!--Z2S:S3_ONLY-->
  const {s,msg}=form;
  if(bad){msg.textContent="Not saved: check the marked fields";return;}
  msg.textContent="Saving...";
  try{
    const r=await call("/api/lua/settings?id="+s.id,
      {method:"POST",headers:{"Content-Type":"application/json"},body:JSON.stringify(values)});
    msg.textContent=await r.text();
  }catch(e){msg.textContent="No answer from the gateway: open the settings again to see if they were saved";return;}
  await refreshAfterStart();
}
<!--Z2S:END_S3_ONLY-->
<!--Z2S:C6_ONLY-->
  const {s,msg,src,fields}=form;
  if(bad){msg.textContent="Not saved: check the marked fields";return;}
  const mine=open&&open.id===s.id;
  if(mine&&changed()&&!confirm("The changes in the editor are not saved. Discard them?"))return;
  let text;
  try{text=withValues(src,fields.map(({f})=>[f.id,values[f.id]??defaultOf(f)]));}
  catch(e){msg.textContent="Not saved: "+e.message;return;}
  const run=(s.active||s.merged)&&(list.state==="RUNNING"||list.state==="ERROR");
  msg.textContent="Saving...";
  try{
    const r=await call("/api/lua/script?id="+s.id+(run?"&run=1":""),
      {method:"POST",headers:{"Content-Type":"text/x-lua"},body:text}),t=await r.text();
    msg.textContent=t;
    if(!r.ok&&!r.headers.get("X-Script-Id"))return;
    src.text=text;
    Object.assign(src,(({from,to,call})=>({from,to,call}))(luaFields(text)));
    if(mine)setEditor({id:s.id,name:s.name},text);
  }catch(e){msg.textContent="No answer from the gateway: open the settings again to see if they were saved";return;}
  await refreshAfterStart();
}
<!--Z2S:END_C6_ONLY-->
async function remove(s){
  if(!confirm("Delete \""+s.name+"\"?"+(s.merged?"\n\nIt is stopped, the scripts merged with it start again.":
    s.active?"\n\nThis script is the running one: it will be stopped.":"")))return;
  await action("delete",s);
  if(form&&form.s.id===s.id)closeForm();
  // its text stays in the editor as a new, unsaved script
  if(open&&open.id===s.id){open=null;saved="";showTitle();}
  await refresh();
  if(s.active||s.merged){await wait(500);await refresh();}
}
async function save(start){
  if(!area.value.trim()){edMsg.textContent="Empty script";return;}
  if(start&&!mayReplace(open?open.id:-1))return;
  let q="",name=open?open.name:"";
  if(open&&open.id)q="?id="+open.id;
  else if(!(open&&start)){           // new, or the running one that has no entry yet
    name=askName("Name of the script",freeName("My script"));
    if(!name){edMsg.textContent="Not saved";return;}
    q="?name="+encodeURIComponent(name);
  }
  if(start&&q)q+="&run=1";
  edMsg.textContent="Saving...";
  const text=area.value;
  let r,t;
  try{
    r=await call("/api/lua/script"+q,{method:"POST",headers:{"Content-Type":"text/x-lua"},body:text});
    t=await r.text();
  }catch(e){edMsg.textContent="Not saved: "+(e.message||"no answer from the gateway");return;}
  const id=Number(r.headers.get("X-Script-Id"));
  if(r.ok||id){
    if(id)open={id,name};
    saved=text;
    showTitle();
    if(form&&form.s.id===id)closeForm();      // it may have other fields now
  }
  edMsg.textContent=t;
  await (start?refreshAfterStart():refresh());
}

async function loadKeys(){
  const r=await call("/api/lua/keys",{cache:"no-store"});
  if(!r.ok){
    keyMsg.textContent=await r.text();
    keyRows.replaceChildren(button("Delete all keys","alizarin",()=>keyAction({do:"deleteall"},"Delete all stored keys?")));
    return;
  }
  const d=await r.json();
  keys.dataset.ready="1";
  keyRows.replaceChildren(...d.keys.map(k=>{
    const text=el("span",{textContent:"{{"+k.name+"}} for "+k.host});
    text.style.cssText="flex:1 1 180px;overflow-wrap:anywhere";
    const row=el("div",{},text,button("Delete","alizarin",
      ()=>keyAction({do:"delete",name:k.name},"Delete the key \""+k.name+"\"?")));
    row.style.cssText="display:flex;gap:6px;align-items:center;padding:4px 0";
    return row;
  }));
  if(!d.keys.length)keyRows.textContent="No keys yet.";
}
async function keyAction(fields,question){
  if(question&&!confirm(question))return false;
  keyMsg.textContent="Saving...";
  const r=await call("/api/lua/keys",{method:"POST",body:new URLSearchParams(fields)});
  const t=await r.text();
  if(r.ok)await loadKeys();
  keyMsg.textContent=t;
  return r.ok;
}
async function saveKey(){
  // a pasted address: keep the host name only
  const host=keyHost.value.trim().replace(/^https?:\/\//i,"").replace(/[\/:?#].*$/,"");
  keyHost.value=host;
  if(await keyAction({do:"save",name:keyName.value.trim(),host,value:keyValue.value.trim()}))
    keyValue.value="";
}

async function loadCa(){
  const r=await call("/api/lua/ca",{cache:"no-store"});
  const t=await r.text();
  if(!r.ok){caMsg.textContent=t;return;}
  caArea.value=t;
  ca.dataset.ready="1";
}
async function saveCa(text){
  text=text.trim();
  caMsg.textContent="Saving...";
  const r=await call("/api/lua/ca",{method:"POST",headers:{"Content-Type":"text/x-pem"},body:text&&text+"\n"});
  caMsg.textContent=await r.text();
  if(r.ok&&!text)caArea.value="";
}

showTitle();
run(refresh);
})();
