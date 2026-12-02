// The Install page's MIDI port list (site/src/install.html): two Jank units told apart by name, the chosen one used, the remembered one selected again.
const fs=require('fs'), path=require('path');
const html=fs.readFileSync(path.join(__dirname,'..','site','install.html'),'utf8');
const src=html.match(/<script type="module">([\s\S]*?)<\/script>/)[1];
const grab=(name,endMarker)=>{const a=src.indexOf(name);const b=src.indexOf(endMarker,a);return src.slice(a,b)};
const code=grab('function jankNames','async function findMidi')+'\n';
const mk=(names,state='connected')=>{const m=new Map();names.forEach((n,i)=>m.set(String(i),{name:n,state}));m.forEach=function(f){Map.prototype.forEach.call(this,f)};return m};
const results=[];
const ok=(c,t)=>{results.push(c);console.log((c?'ok  ':'FAIL')+' '+t)};
function run(names,sel,stored){
  const midiSel={value:sel,replaceChildren(...o){this.opts=o},disabled:false};
  const midiAccess={outputs:mk(names),inputs:mk(names)};
  global.localStorage={getItem:()=>stored};
  class Option{constructor(t,v){this.text=t;this.value=v}}
  const f=new Function('midiSel','midiAccess','PORT_KEY','Option',code+';return {jankNames,jankPorts,listMidi};');
  const r=f(midiSel,midiAccess,'k',Option);
  return {midiSel,...r,access:midiAccess};
}
let t=run(['Jank-EF00','Digitone','Jank-FB58'],'',null);
ok(JSON.stringify(t.jankNames(t.access))==='["Jank-EF00","Jank-FB58"]','two units listed by name, Digitone left out');
ok(t.jankPorts(t.access)===null,'two units and nothing chosen: no guess');
t.midiSel.value='Jank-FB58'; const p=t.jankPorts(t.access);
ok(p&&p.o.name==='Jank-FB58'&&p.i.name==='Jank-FB58','the chosen unit is used for in and out');
t=run(['Jank-EF00','Jank-FB58'],'',null); t.listMidi();
ok(t.midiSel.opts[0].text==='choose one...'&&t.midiSel.value==='','several units: first option asks to choose, nothing selected');
t=run(['Jank-EF00','Jank-FB58'],'',"Jank-EF00"); t.listMidi();
ok(t.midiSel.value==='Jank-EF00','the remembered unit is selected again');
t=run(['Jank'],'',null); t.listMidi();
ok(t.midiSel.value==='Jank'&&t.jankPorts(t.access).o.name==='Jank','one unit: selected by itself');
t=run(['Jank'],'Jank-FB58',null);
ok(t.jankPorts(t.access)&&t.jankPorts(t.access).o.name==='Jank','after a restart under another name the only Jank is followed');
t=run([],'',null); t.listMidi();
ok(t.midiSel.opts[0].text==='no Jank port found'&&t.midiSel.disabled,'none: says so');
console.log('installports: '+results.length+' checks, '+results.filter(x=>!x).length+' failed');
process.exit(results.every(Boolean)?0:1);
