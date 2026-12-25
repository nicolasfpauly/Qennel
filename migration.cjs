const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue='yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
const b=JSON.parse(fs.readFileSync('profile.json'))
const row=(n,crc='deadbeef',dir='plugins')=>['feature',n,'knl',dir+'/'+n+'.knl','1.0.0','','37100',crc,'loaded']
const inv={core:b.core,rows:[row('transfer','8d70df1d','content'),row('qatsi'),row('other')]}
const plan=()=>migration(b,inv)
assert(plan().some(x=>x.action==='KEEP'&&x.name==='qatsi'))
assert(plan().some(x=>x.action==='UNKNOWN'&&!x.block&&x.name==='other'))
assert(plan().some(x=>x.action==='INSTALL'&&x.name==='transfer'))
assert(!plan().some(x=>x.block||x.action==='REMOVE'))
inv.rows.push(row('transfer','bd2cbd0d'))
assert(plan().some(x=>x.action==='UPDATE'))
inv.rows[3][7]='abcd'
assert(plan().some(x=>x.block&&x.action==='UNKNOWN'))
inv.rows[3]=row('tapes')
assert(plan().some(x=>x.block&&x.action==='INCOMPATIBLE'))
b.migration.before=['other']
assert(plan().some(x=>x.block&&x.action==='REMOVE'))
console.log('Migration OK')
}).toString()+')()')
