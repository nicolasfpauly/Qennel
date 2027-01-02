const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue=globalThis.cancel?'no':'yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
const bank=require('./presets.json').concat(require('./shanti.json'))
bank.forEach(presetFile)
const r=bank.find(p=>p.size>80000)
const gen=soundRow(makeSound('wavetable','test 01'))
let dup=false,fail=false,live=true,applied=false,wrong=false,result=1,received=[],ops=[],prompt
scan=async()=>({rows:[],off:[]})
confirmAction=async title=>{prompt=title;return !globalThis.cancel}
ask=async(cmd,payload=empty)=>{
 ops.push(cmd)
 assert(pack(payload).length+9<=96)
 const ok=(...data)=>({code:0,data:Uint8Array.from(data)})
 if(cmd===1)return ok(...word(1),live?35:3)
 if(cmd===14){
  if(payload[0]===2)return ok(...word(wrong?9:5),0,1,result)
  if(!payload[1])return ok(...word(1),1,...encoder.encode('other\ttest\tp\n'))
  return ok(...word(2),0,...encoder.encode(dup?r.engine+'\t'+r.name+'\tp\n':''))
 }
 if(cmd===6||cmd===4)return ok()
 if(cmd===2){received=[];applied=false;return ok()}
 if(cmd===3){
  assert.equal(readWord(Uint8Array.from(payload)),received.length)
  received.push(...payload.slice(4))
  return ok(...word(fail?0:received.length))
 }
 if(cmd===13){applied=true;return ok(...word(5))}
 throw Error('unexpected command '+cmd)
}
const sendOne=(p=r)=>sendPreset(p,()=>true)
await sendOne()
assert(applied);assert.deepEqual(Buffer.from(received),Buffer.from(r.data,'base64'))
await sendOne(gen);assert.deepEqual(Buffer.from(received),Buffer.from(gen.data,'base64'))
dup=true;globalThis.cancel=true;ops=[]
await sendOne();assert.match(prompt,/replace/);assert(ops.every(x=>[1,14].includes(x)))
globalThis.cancel=false;result=2;await sendOne();assert.match($('note').textContent,/replaced/)
live=false;await assert.rejects(sendOne(),/compatible/)
live=true;fail=true;await assert.rejects(sendOne(),/acknowledgement/);assert.equal(ops.at(-1),6);assert(!applied)
fail=false;wrong=true;ops=[];await assert.rejects(sendOne(),/unconfirmed/);assert.equal(ops.filter(x=>x===13).length,1)
wrong=false;result=19;await assert.rejects(sendOne(),/no room/)
await assert.rejects(sendPresets([gen,gen],()=>true),/same destination/)
let staged=0,batches=[],success=[],partial=false
const original=ask
ask=async(cmd,payload)=>{
 if(cmd===6)staged=0
 if(cmd===4)staged++
 if(cmd===13)batches.push(staged)
 if(cmd===14&&payload[0]===2)return {code:0,data:Uint8Array.from([...word(5),0,staged,...Array.from({length:staged},(_,i)=>partial&&i===1?19:1)])}
 return original(cmd,payload)
}
dup=false
const many=bank.slice(0,65)
await sendPresets(many,()=>true,p=>success.push(p))
assert.deepEqual(success,many);assert.deepEqual(batches,[64,1])
partial=true;success=[]
await assert.rejects(sendPresets(many,()=>true,p=>success.push(p)),/63 .*confirmed/)
assert.equal(success.length,63);assert(!success.includes(many[1]));assert.deepEqual(batches,[64,1,64])
assert(installedEngines(sample()).has('wavetable'))
const engines=installedEngines(sample())
const shanti=bank.filter(r=>r.engine==='shanti')
assert.equal(shanti.length,28)
assert.equal(new Set(shanti.map(r=>presetFile(r).path)).size,28)
for(const r of shanti){
 assert.equal(r.patch.type,'shanti')
 assert.equal(presetStatus(r,new Set(),()=>false,new Set()),'no synth')
 assert.equal(presetStatus(r,engines,()=>false,new Set()),'inactive')
 assert.equal(presetStatus(r,engines,()=>false,activeEngines(sample())),'missing')
 assert.equal(presetStatus(r,engines,()=>true,activeEngines(sample())),'on op-1')
}
const actual={rows:[['synth','ELG'],['synth','wavetable'],['synth','pew'],['synth','yokai'],['fx','filter']],off:['PEW']}
;['loaded','failed','loaded','off','loaded'].forEach((state,i)=>actual.rows[i][8]=state)
const present=installedEngines(actual),active=activeEngines(actual)
assert.deepEqual([...active],['elg'])
assert.deepEqual([...present],['elg','wavetable','pew','yokai'])
for(const engine of ['wavetable','pew','yokai'])assert.equal(presetStatus({engine,name:'new'},present,()=>false,active),'inactive')
assert.equal(presetStatus({engine:'elg',name:'new'},present,()=>false,active),'missing')
assert.equal(presetStatus({engine:'elg',name:'new'},present,()=>true,active),'on op-1')
assert.equal(presetStatus({engine:'filter',name:'new'},present,()=>false,active),'no synth')
assert.equal(presetStatus({engine:'elg',name:'new'},present,null,active),'—')
const demoRow={engine:'elg',name:'Aurora'}
ask=async(cmd,payload)=>{
 assert.equal(cmd,14)
 const page=payload[0]===1?(payload[1]?'drum\tkit b\tk\n':'drum\tkit a\tk\n'):payload[1]?'elg\taurora\tp\nelg\tpiano\ts\nelg\ttrun\tp\tc\n':'other\tlead\tp\n'
 return {code:0,data:Uint8Array.from([...word(payload[1]?2:1),payload[1]?0:1,...encoder.encode(page)])}
}
const lookup=await presetIndex()
const kits=await presetIndex(1)
assert.equal(kits({folder:'drum',name:'kit b'}),true)
assert.deepEqual(drumSnapshot.rows.map(r=>r.name),['kit a','kit b'])
assert.equal(presetSnapshot.rows.filter(r=>r.sample).length,1)
assert.equal(presetSnapshot.rows.length,4)
assert.equal(presetSnapshot.rows[2].sample,true)
assert.equal(presetSnapshot.rows[3].cut,true)
const device=deviceRows([{engine:'speak',name:'clean voice'},{engine:'speak',name:'clean voice'},{engine:'elg',name:'Aurora'}])
assert.equal(new Set(device.map(r=>r.id)).size,3)
assert.equal(device[1].copy,2)
assert(!uniqueDevicePreset(device[0],device))
assert(!uniqueDevicePreset(device[1],device))
assert(uniqueDevicePreset(device[2],device))
assert(!uniqueDevicePreset(device[2],null))
const keys=['elg','speak','norn','absent']
assert.deepEqual(deviceEngineGroups(keys,new Set(['speak','norn']),device,true),{available:['speak'],empty:['norn'],other:['elg']})
assert.deepEqual(deviceEngineGroups(keys,null,device,false),{available:['elg','speak'],empty:[],other:[]})
assert.equal(device[0].origin,'device')
assert.equal(combinePresets([demoRow],device).length,3)
assert.equal(presetStatus(device[0],new Set(),null),'on op-1')
assert.throws(()=>presetFile(device[0]),/disk mode/)

const status=(name,engine='elg')=>presetStatus({engine,name},engines,lookup)
assert.equal(status('Aurora'),'on op-1')
assert.equal(status('lead'),'missing')
assert.equal(status('lead','other'),'on op-1')
assert.equal(status('absent','other'),'no synth')
assert.equal(status('piano'),'conflict')
assert.equal(status('truncated'),'conflict')
assert.equal(presetStatus(demoRow,engines,null),'—')
ask=original;dup=true;ops=[]
scan=async()=>({rows:[['synth',r.engine]],off:[]})
await assert.rejects(sendPresets([r],()=>true,()=>{},true),/inventory changed/)
assert(ops.every(x=>[1,14].includes(x)))
dup=false;scan=async()=>({rows:[],off:[]})
await assert.rejects(sendPresets([r],()=>true,()=>{},true),/inventory changed/)
assert(ops.every(x=>[1,14].includes(x)))
scan=async()=>({rows:[['synth',r.engine,'knl','','','','','','failed']],off:[]})
await assert.rejects(sendPresets([r],()=>true,()=>{},true),/inventory changed/)
assert(ops.every(x=>[1,14].includes(x)))
// Exercise the real packet writer and verify the sequencer list after APPLY.
setPorts=async()=>{}
const seqRows=['seq-synth','seq-drum'].flatMap(kind=>['endless','finger'].map(type=>({
 kind,type,name:'orbit',pattern:type==='endless'?'E1;24,50,0,0,0;0:1/x;':'F1;50,0'+',16'.repeat(14)+';'+'FF'.repeat(896)
})))
let seqQueue=[],caps=36,committed=false,missing=false,paths=[],replaced=false
ask=async(cmd,payload=empty)=>{
 const ok=(...data)=>({code:0,data:Uint8Array.from(data)})
 assert(pack(payload).length+9<=96)
 if(cmd===1)return ok(...word(1),32,caps)
 if(cmd===14){
  const [page]=payload
  if(page===2)return ok(...word(8),0,seqQueue.length,...seqQueue.map(()=>1))
  assert([6,7].includes(page))
  const list=committed&&!missing?'endless\torbit\tf\nfinger\torbit\tf\n':replaced?'endless\torbit\tf\n':''
  return ok(...word(2),0,...encoder.encode(list))
 }
 if(cmd===2){paths.push(decoder.decode(Uint8Array.from(payload.slice(8,-1))));received=[]}
 if(cmd===3){received.push(...payload.slice(4));return ok(...word(received.length))}
 if(cmd===4)seqQueue.push(JSON.parse(decoder.decode(Uint8Array.from(received))))
 if(cmd===13){committed=true;return ok(...word(8))}
 return ok()
}
const sendSeq=()=>sendPresets(seqRows,()=>true)
caps=32;await assert.rejects(sendSeq(),/live sequence/)
caps=36;window.opDiskMounted=true;await assert.rejects(sendSeq(),/disk mode/);window.opDiskMounted=false
replaced=true;globalThis.cancel=true;await sendOne(seqRows[0]);assert.match(prompt,/replace/);assert.equal(paths.length,0)
globalThis.cancel=false;replaced=false
await sendSeq();assert.deepEqual(seqQueue,seqRows)
assert.deepEqual(paths,seqRows.map(o=>'presets/'+o.kind+'/'+o.type+'/orbit.json'))
seqQueue=[];committed=false;missing=true
await assert.rejects(sendSeq(),/missing from op-1/)
assert.throws(()=>sequenceWire({...seqRows[0],name:'../invalid'}))
mock=true;ops=[];await assert.rejects(sendOne(),/pending/);assert(!ops.length)
console.log('Preset send tests passed')
}).toString()+')()').catch(e=>{console.error(e);process.exitCode=1})
