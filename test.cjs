const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue=globalThis.cancel?'no':'yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
// Finder deliveries append without sending MIDI or discarding prior entries.
function finderFixture(name){
 const b=Buffer.alloc(144)
 b.write('KNPL');b.writeUInt16LE(1,4);b.writeUInt16LE(144,6);b.writeUInt32LE(144,8)
 b.writeUInt16LE(2,16);b[18]=1;b.write(name,20);b.writeUInt32LE(crc32(b,12)>>>0,12)
 return b.toString('base64')
}
assert(await queueFinderPlugin('first.knl',finderFixture('first')))
assert(await queueFinderPlugin('second.KNL',finderFixture('second')))
assert(!await queueFinderPlugin('renamed.knl',finderFixture('first')))
assert(!await queueFinderPlugin('broken.knl','AAAA'))
assert(!await queueFinderPlugin('oversize.knl',''))
assert.deepEqual(plugin.map(p=>p.name),['first','second'])
assert(send.disabled)
busy=true;assert(!await queueFinderPlugin('third.knl',finderFixture('third')));busy=false
assert.equal(plugin.length,2)
$('discard').onclick();assert.equal(plugin,null)
console.log('Finder queue OK')
// CoreMIDI reconnect diagnostics, retrying only incomplete enumeration.
let midiReplies=[{ok:false,retry:true,message:'Ports incomplets'},{ok:true,message:'OP-1 MIDI'}]
window.webkit={messageHandlers:{midi:{postMessage:async body=>{assert.equal(body,'connect');return midiReplies.shift()}}}}
await setPorts();assert.equal(midiReplies.length,0);assert.equal(offline,false)
midiReplies=[{ok:false,retry:false,message:'Ports ambigus'}]
await assert.rejects(setPorts(),/Ports ambigus/);assert.equal(offline,true)
midiReplies=[{ok:false,retry:false,message:'Aucun OP-1 original'}]
await assert.rejects(setPorts(),/Aucun OP-1 original/)
$('demo').onclick()
assert.equal(visible.length,3)
$('all').onchange({target:{checked:true}})
$('search').value='key';render()
$('all').onchange({target:{checked:false}})
assert.equal(selected.size,2)
assert.equal($('summary').textContent,'2 selected · 2 hidden by filters')
mock=false;let staged=[],calls=[],fail=true
scan=async()=>structuredClone(inventory)
ask=async(cmd,data)=>{
calls.push(cmd)
if(cmd===6)staged=[]
if(cmd===10){staged.push(decoder.decode(Uint8Array.from(data.slice(0,-1))));if(fail&&staged.length===2)return {code:8}}
if(cmd===5)inventory.rows=inventory.rows.filter(r=>!staged.includes(r[3]))
return {code:0}
}
async function remove(){ $('remove').onclick();while(busy)await new Promise(r=>setTimeout(r,1)) }
await remove();assert.deepEqual(calls,[6,10,10,6]);assert.equal(inventory.rows.length,4)
fail=false;calls=[];await remove();assert.deepEqual(calls,[6,10,10,5]);assert.deepEqual(inventory.rows.map(r=>r[1]),['keyview','settings']);assert.equal(selected.size,0)
// Combine a deletion with a replacement (same target is never staged twice).
$('demo').onclick();mock=false
const original=structuredClone(inventory)
plugin=[{name:'chordmaster',path:'plugins/chordmaster.knl',bytes:new Uint8Array(128),digest:0x12345678,fileCrc:0}]
selected.add('plugins/chordmaster.knl');selected.add('plugins/tanpura.knl');render()
assert.equal($('send').disabled,false)
assert.equal($('remove').textContent,'1 to remove + 1 to upload')
let putPath,putSize,failEnd=false,waitKey=false,cancelKey=false
ask=async(cmd,data)=>{
 calls.push(cmd)
 if(cmd===6){staged=[];putPath=null}
 if(cmd===10)staged.push(decoder.decode(Uint8Array.from(data.slice(0,-1))))
 if(cmd===2){putSize=readWord(Uint8Array.from(data));putPath=decoder.decode(Uint8Array.from(data.slice(8,-1)));assert(!staged.includes(putPath))}
 if(cmd===3)return {code:0,data:Uint8Array.from(word(readWord(Uint8Array.from(data))+data.length-4))}
 if(cmd===4&&failEnd)return {code:8}
 if(cmd===5){
  if(waitKey){waitKey=false;return {code:9}}
  if(cancelKey){staged=[];putPath=null;return {code:2}}
  inventory.rows=inventory.rows.filter(r=>!staged.includes(r[3])&&r[3]!==putPath)
  if(putPath)inventory.rows.unshift(['feature','chordmaster','knl',putPath,'','',String(putSize),'12345678','loaded'])
 }
 return {code:0}
}
async function apply(){ $('remove').onclick();while(busy)await new Promise(r=>setTimeout(r,1)) }
calls=[];globalThis.cancel=true;await apply();globalThis.cancel=false
assert.deepEqual(calls,[]);assert.deepEqual(inventory,original)
calls=[];failEnd=true;await apply();assert.deepEqual(calls,[6,10,2,3,3,4,6]);assert.deepEqual(inventory,original)
calls=[];failEnd=false;waitKey=true;cancelKey=true;await apply()
assert.deepEqual(calls,[6,10,2,3,3,4,5,5]);assert.deepEqual(inventory,original);assert.equal(sent,null)
calls=[];waitKey=true;cancelKey=false;await apply()
assert.deepEqual(calls,[6,10,2,3,3,4,5,5]);assert(!inventory.rows.some(r=>r[1]==='tanpura'))
assert.equal(inventory.rows.find(r=>r[1]==='chordmaster')[7],'12345678');assert.equal(selected.size,0)
assert.equal(plugin,null);assert.equal(sent,null);assert.equal($('note').className,'')
// With no selection, choosing a plugin is still a regular install.
plugin=[{name:'chordmaster',path:'plugins/chordmaster.knl',bytes:new Uint8Array(128),digest:0x12345678,fileCrc:0}]
calls=[];send.onclick();while(busy)await new Promise(r=>setTimeout(r,1))
assert.deepEqual(calls,[6,2,3,3,4,5])
console.log('Batch delete, combined replace/delete, cancellation, transfer failure and single install: OK')
console.log($('note').textContent)
}).toString()+')()')
