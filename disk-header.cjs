const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const html=fs.readFileSync('Qennel.html','utf8'),media=fs.readFileSync('media.js','utf8')
assert(!media.includes('addDiskIndicator')&&!html.includes('addDiskIndicator'))
const dom={},$=k=>dom[k]??={},connect=$('connect')
let check,release,device='123',ejects=0
const ctx={connect,$,window:{webkit:{messageHandlers:{midi:{}}}},mock:false,offline:false,inventory:null,sent:false,busy:false,document:{querySelectorAll:()=>[]},
 setInterval:f=>check=f,setTimeout(){},clearTimeout(){},msg(){},bridge:async r=>{
 if(r.diskMedia==='poll')return {mounted:device}
 if(r.diskMedia==='autoFiles')return new Promise(resolve=>release=()=>resolve([]))
 if(r.diskMedia==='synthMetadata')return {}
 if(r.diskMedia==='ejectOriginal'){assert.equal(r.mounted,device);ejects++;device='';return true}
 throw Error('unknown action')
}}
vm.runInNewContext(html.slice(html.indexOf('function renderConnection(){'),html.indexOf("$('demo').onclick=()=>{",html.indexOf('function renderConnection(){')))+media.slice(media.lastIndexOf(';(()=>{')),ctx)
;(async()=>{
 $('library')._updateSources=()=>{throw Error('detached library sidebar')}
 ctx.window.diskActive=()=>''
 const load=check();await new Promise(setImmediate)
 assert.match(ctx.window.diskCompareHint,/comparing/);assert.match(connect.textContent,/disk mode/);assert(connect.disabled)
 await connect.onclick();assert.equal(ejects,0)
 release();await load;assert(!connect.disabled)
 $('refreshSpace').onclick();assert.equal(ejects,0)
 const changed=check();const prev=device;device='456';await connect.onclick();await changed
 assert.equal(ejects,0);device=prev
 await connect.onclick();assert.equal(ejects,1);assert.match(connect.textContent,/connect op-1/)
})().catch(e=>{console.error(e);process.exitCode=1})
