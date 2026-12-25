const fs=require('fs'), assert=require('node:assert/strict')
const bank=require('./presets.json')
const html=fs.readFileSync('Qennel.html','utf8')
eval(html.slice(html.indexOf('const profiles=new Map'),html.indexOf('async function setupPresets'))+`
assert.equal(bank.length,500)
assert.equal(synthDefaults.size,43)
assert.deepEqual([...synthDefaults.keys()].filter(e=>!bank.some(r=>r.engine===e)).sort(),['chimera','cross','moai','tine'])
for(const engine of [...synthDefaults.keys(),'new_synth']){
 for(let i=0;i<40;i++){
  const p=makeSound(engine,engine+' '+i)
  assert(p.knobs.every(v=>v>=0&&v<=32767&&Number.isInteger(v)))
  const row=soundRow(p),out=Buffer.from(row.data,'base64')
  assert.deepEqual(row,soundRow(JSON.parse(JSON.stringify(p))))
  const ref=Buffer.from(bank[0].data,'base64')
  assert.deepEqual(out.subarray(8,100),ref.subarray(8,100))
  assert.equal(out.readUInt32BE(4),out.length-8)
  const end=104+out.readUInt32BE(100)
  assert.equal(end%2,0)
  assert.deepEqual(JSON.parse(out.toString('utf8',108,end)),p)
  assert.deepEqual(out.subarray(end),ref.subarray(-16))
  const known=bank.filter(r=>r.engine===engine)
  if(known.length)assert(known.some(r=>r.patch.knobs[4]===p.knobs[4]),engine)
 }
}
console.log('1760 generated patches and round trips OK')
`)
