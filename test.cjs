const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue='yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
$('demo').onclick()
assert.equal(visible.length,3)
$('all').onchange({target:{checked:true}})
$('search').value='key';render()
$('all').onchange({target:{checked:false}})
assert.equal(selected.size,2)
assert.equal($('summary').textContent,'2 hors filtre')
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
console.log($('note').textContent)
}).toString()+')()')
