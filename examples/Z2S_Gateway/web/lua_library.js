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
box.replaceChildren(rows,info,listMsg,title,area,bar,keys,ca);
<!--Z2S:S3_ONLY-->
listMsg.after(mainBar);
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
async function remove(s){
  if(!confirm("Delete \""+s.name+"\"?"+(s.merged?"\n\nIt is stopped, the scripts merged with it start again.":
    s.active?"\n\nThis script is the running one: it will be stopped.":"")))return;
  await action("delete",s);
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
