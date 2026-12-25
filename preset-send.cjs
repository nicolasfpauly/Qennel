const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue=globalThis.cancel?'no':'yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
const bank=require('./presets.json')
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
const demoRow={engine:'elg',name:'Aurora'}
ask=async(cmd,payload)=>{
 assert.equal(cmd,14)
 const page=payload[1]?'elg\taurora\tp\nelg\tpiano\ts\nelg\ttrun\tp\tc\n':'other\tlead\tp\n'
 return {code:0,data:Uint8Array.from([...word(payload[1]?2:1),payload[1]?0:1,...encoder.encode(page)])}
}
const lookup=await presetIndex()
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
mock=true;ops=[];await assert.rejects(sendOne(),/pending/);assert(!ops.length)
console.log('Preset send tests passed')
}).toString()+')()').catch(e=>{console.error(e);process.exitCode=1})
