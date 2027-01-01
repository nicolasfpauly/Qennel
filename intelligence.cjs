const fs=require('fs'),assert=require('node:assert/strict')
const window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0}}
const extra=fs.readFileSync('intelligence.js','utf8').replace(' if(!window.webkit',' window.model={snapshot,compare,newer,updateFor};if(!window.webkit')
const html=fs.readFileSync('Qennel.html','utf8')
eval(html.split('<script>')[1].split('</script>')[0].replace('/*disk-media*/',extra)+'\n;('+function(){
 const {newer,compare,snapshot}=window.model
 assert.equal(newer('v1.10','1.9.9'),true)
 assert.equal(newer('1.1','1.1.0'),false)
 assert.equal(newer('1.1-rc1','1.0'),null)
 const r=(name,bytes=12000)=>['synth',name,'knl','plugins/'+name+'.knl','1','',String(bytes),'01','loaded']
 const inv={rows:[r('pew'),r('shanti'),r('capture',999999),r('settings',80000)],off:['pew']}
 const x=compare(inv,[]).find(x=>x.name==='pew')
 const eligible=(v,tags={},n=1)=>window.model.updateFor(x,Array(n).fill({latest_version:v,releases:[{version:v,withdrawn:false,files:[{format:'knl',firmwares:['hundekraft'],filename:'pew.knl'}]}]}),tags).eligible
 assert(eligible('1.1'));assert(!eligible('1.0'));assert(!eligible('1.2-rc1'));assert(!eligible('2',{},2));assert(eligible('',{pew:'v2'}))
 assert(!window.model.updateFor({...x,change:'conflict'},[],{pew:'v2'}).eligible)
 const saved=snapshot(inv)
 inv.rows.splice(1,1);inv.rows.push(r('other'));inv.off=[]
 const get=n=>compare(inv,saved).find(x=>x.name===n).change
 assert.equal(get('pew'),'disable')
 assert.equal(get('other'),'keep')
 assert.equal(get('shanti'),'missing')
 inv.rows.push(r('pew'))
 assert.equal(get('pew'),'conflict')
 const plan=ramPlan(inv,500,['other'])
 assert.equal(plan.proposed.length,0)
 assert.equal(ramPlan(inv,1).proposed[0].name,'other')
 assert.equal(inv.off.length,0)
 console.log('version, profiles, conflicts and protected ram candidates ok')
}+')()')
