const fs=require('fs'),assert=require('node:assert/strict')
const window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0}}
const extra=fs.readFileSync('intelligence.js','utf8').replace(' if(!window.webkit',' window.model={snapshot,compare,newer,updateFor,verifyCandidates};if(!window.webkit')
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
 const tape={...x,name:'tape_drive',now:{version:'0.3'}}
 const file={format:'knl',firmwares:['hundekraft'],filename:'tape_drive.knl',sha256:'e3b835fb906f24fc12e032feb9d859d2eef15ee8759bfa648aa4cfadff74a772'}
 const ports=[{latest_version:'0.5',releases:[{version:'0.5',withdrawn:false,files:[file]}]}]
 assert.equal(window.model.updateFor(tape,ports,{}).eligible,false)
 file.sha256='new build'
 assert.equal(window.model.updateFor(tape,ports,{}).eligible,true)
 const amp=r('amp',38264);amp[7]='5E453ADB'
 const entry=compare({rows:[amp]},[])[0]
 const f={...file,filename:'amp.knl',size:38264,sha256:'9c00d7c24c1b51ba7719fc8eb32f28396734cc08acd7b04092173a4e7c88ed5d'}
 const catalog=[{latest_version:'3.3',releases:[{version:'3.3',withdrawn:false,files:[f]}]}]
 const check=tags=>window.model.updateFor(entry,catalog,tags||{}).eligible
 assert(!check());assert(check({amp:'4'}))
 amp[7]='5e453ada';assert(check())
 amp[7]='5e453adb';amp[6]='38263';assert(check())
 amp[6]='38264';f.sha256='another';assert(check())
 window.model.verifyCandidates({rows:[amp]},catalog,new Set(),async()=>({path:'plugins/amp.knl',bytes:{length:38264},digest:0x5e453adb})).then(()=>assert(!check()))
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
