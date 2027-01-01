const fs=require('fs'),assert=require('node:assert/strict')
const window=globalThis,els={},document={createElement(tag){return {tag,value:'',selectedIndex:0,style:{},children:[],addEventListener(){},setAttribute(){},append(...a){this.children.push(...a)},replaceChildren(){this.children=[]},set id(id){els[id]=this},showModal(){this.open=true},close(){this.open=false},remove(){},get selectedOptions(){return this.children.filter(x=>x.value===this.value)}}},getElementById:id=>els[id]??=document.createElement('div')}
document.body=document.createElement('body')
const html=fs.readFileSync('Qennel.html','utf8')
const create=document.createElement
document.createElement=tag=>{
 const n=create(tag),classes=new Set()
 return Object.assign(n,{focus(){},validity:{valid:true},classList:{add(k){classes.add(k)},toggle(k,v){if(v)classes.add(k);else classes.delete(k)},contains:k=>classes.has(k)}})
}
const setInterval=()=>0,matchMedia=()=>({addEventListener(){}}),addEventListener=()=>{}
window.addEventListener=addEventListener
eval([html.split('<script>')[1].split('</script>')[0],...['media.js','projects.js'].map(file=>fs.readFileSync(file,'utf8'))].join('\n')+'\n;('+(async function(){
 mock=true;inventory=sample()
 const flat=n=>[n,...n.children.flatMap(flat)]
 const all=()=>flat($('projects'))
 const entries=()=>all().filter(n=>n.className==='prEntry'&&!n.hidden)
 const button=t=>all().find(e=>e.textContent===t)
 await window.projectsTab('projects')
 assert.equal(entries().length,3)
 assert.equal(all().filter(n=>n.className==='prLane').length,12)
 for(const entry of entries()){
  const lanes=flat(entry).filter(n=>n.className==='prTrack')
  assert.equal(lanes.length,4)
  lanes[0].children[1].onclick();assert(lanes[0].classList.contains('quiet'))
  lanes[0].children[1].onclick();lanes[1].children[2].onclick()
  assert(lanes[0].classList.contains('quiet'));assert(!lanes[1].classList.contains('quiet'))
  lanes[1].children[2].onclick();assert(!lanes[0].classList.contains('quiet'))
 }
 const picker=all().find(n=>n.tag==='select')
 assert.equal(picker.children.length,2)
 picker.value=picker.children[1].value;await picker.onchange()
 assert(button('128 bpm'))
 const search=all().find(n=>n.type==='search')
 search.value='glass';search.oninput();assert.equal(entries().length,1)
 await entries()[0].onclick()
 flat(entries()[0]).find(n=>n.textContent==='save new version').onclick()
 const dialog=document.body.children.at(-1)
 await flat(dialog).find(n=>n.textContent==='save').onclick()
 await window.projectsTab('projects')
 assert.equal(entries().length,3)
 assert.equal(flat(entries().find(e=>e.classList.contains('current'))).find(n=>n.tag==='select').children.length,2)
 const t=window.demoProject('demo-2')
 assert(window.projectSignal(t.rows[0],t.clips,400).some(x=>x!==0))
 assert.equal(window.projectTape().local,undefined)
 console.log('projects demo · archive, history, filters, preview and isolated version save ok')
})+')()')
