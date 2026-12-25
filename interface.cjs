const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue='yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
const b={...JSON.parse(fs.readFileSync('profile.json')),id:'test',trusted:true}
window.webkit={messageHandlers:{midi:{postMessage:async req=>{assert(['list','status'].includes(req.op));return {root:'Builds',issues:[],builds:[b],state:{phase:'idle'},requested:{},validated:{}}}}}}
global.setInterval=()=>{}
setupManager()
await new Promise(r=>setImmediate(r))
assert.match($('details').textContent,/sha-256 verified/)
assert($('latest').disabled)
inventory={core:b.core,rows:[],off:[]}
render()
assert(!$('latest').disabled)
$('latest').onclick()
assert(!$('arm').disabled)
assert(!$('applyKn').disabled)
console.log('Manager startup and preview OK')
}).toString()+')()')
