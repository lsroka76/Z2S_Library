// Settings on a C6: the browser writes the values into the script's text. Each
// text is saved twice; the form has to read back the same fields and values.
const fs=require("fs"),[,,lib]=process.argv;
const src=fs.readFileSync(lib,"utf8").replace(/<!--Z2S:S3_ONLY-->[^]*?<!--Z2S:END_S3_ONLY-->/g,"").replace(/<!--Z2S:\w+-->/g,"");
const part=(a,b)=>src.slice(src.indexOf(a),src.indexOf(b));
const {luaFields,withValues}=new Function(part("function luaFields","// kinds and styles")+"return {luaFields,withValues};")();
let bad=0,n=0;
const check=(what,ok)=>{n++;if(!ok){bad++;console.log("FAILED: "+what);}};
const read=text=>{const r=luaFields(text);if(r)r.text=text;return r;};
const plain=v=>Object.fromEntries(Object.entries(v).map(([k,x])=>[k,x&&x.list?x.list:x]));
const FIELDS='{id="relay", type="channel"}, -- a comment } )\n  {id="t", label="}]]"}, --[[ block ]]\n';
const VALUES={relay:50,list:[7,8],none:[],temp:-18.5,on:true,off:false,text:'q"\\ } ]==] \u0105',lines:"a\nb",empty:"",time:"07:30"};
for(const [a,b] of [["z2s.settings({\n  ","})"],["z2s.settings{\n  ","}"],["z2s.settings ( {","} )"]]){
  const text='-- z2s.settings{} in a comment\nlocal a = "z2s.settings{}"\nlocal set = '+a+FIELDS+b+"\nprint(set.relay)\n";
  const first=read(text);
  check("fields "+a,first&&first.list.length===2&&Object.keys(first.values).length===0);
  const one=withValues(first,Object.entries(VALUES)),again=read(one);
  check("values "+a,JSON.stringify(plain(again.values))===JSON.stringify(VALUES));
  check("same fields "+a,JSON.stringify(again.list)===JSON.stringify(first.list));
  check("same lines "+a,one.split("\n").length===text.split("\n").length);
  check("rest of the text "+a,one.startsWith(text.slice(0,first.from))&&one.endsWith("}\nprint(set.relay)\n"));
  check("second save "+a,withValues(again,Object.entries(VALUES))===one);
  const two=read(withValues(again,[["relay",51],["gone",undefined]]));
  check("new values "+a,JSON.stringify(two.values)==='{"relay":51}');
}
check("no settings",read("print(1)")===null);
const fails=f=>{try{f();return false;}catch(e){return true;}};
check("]==] refused",fails(()=>withValues(read('z2s.settings{{id="a", label="]==]"}}'),[])));
check("calculated value refused",fails(()=>read("z2s.settings{{id=x}}")));
check("values missing",fails(()=>read('local s = --[==[z2s.settings{{id="a"}}]==] nil')));
console.log((bad?"FAILED":"OK")+", "+n+" checks of settings in the text (C6)");
process.exit(bad?1:0);
