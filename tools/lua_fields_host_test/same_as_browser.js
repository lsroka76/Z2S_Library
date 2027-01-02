// The fields the display shows = those the web form shows with tft = true
const fs=require("fs"),[,,lib,dir]=process.argv;
// as the S3 gets it
const src=fs.readFileSync(lib,"utf8").replace(/<!--Z2S:C6_ONLY-->[^]*?<!--Z2S:END_C6_ONLY-->/g,"").replace(/<!--Z2S:\w+-->/g,"");
const luaFields=eval("("+src.slice(src.indexOf("function luaFields"),src.indexOf("// kinds and styles"))+")");
let bad=0,n=0;
for(const f of fs.readdirSync(dir).filter(x=>x.endsWith(".lua"))){
  let want;
  try{
    want=(luaFields(fs.readFileSync(dir+"/"+f,"utf8"))||[])
      .filter(x=>x.tft&&typeof x.id==="string"&&x.id&&x.id.length<25&&["number","switch","time"].includes(x.type)).map(x=>x.id).join(" ");
  }catch(e){want="error "+/line \d+/.exec(e.message)[0];}
  const got=fs.readFileSync(dir+"/"+f.replace(".lua",".txt"),"utf8");
  n++;
  if(want!==got){bad++;console.log("DIFFERENT "+f+": browser \""+want+"\", display \""+got+"\"");}
}
console.log((bad?"FAILED":"OK")+", "+n+" texts as in the browser");
process.exit(bad?1:0);
