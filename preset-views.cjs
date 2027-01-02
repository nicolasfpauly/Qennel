const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const source=fs.readFileSync('Qennel.html','utf8')
const code=source.slice(source.indexOf(' const familyViews='),source.indexOf(' function drawSequenceList('))
const node=(tag,textContent,className)=>({tag,textContent,className,children:[],dataset:{},setAttribute(k,v){this[k]=v},append(...xs){this.children.push(...xs)},replaceChildren(...xs){this.children=xs},querySelectorAll(){return []}})
for(const kind of ['drum','sampler','fx','lfo','seq']){
 const els={},$=id=>els[id]??=node(),list=$('list'),stars=new Set(),calls=[]
 const json=['fx','lfo','seq'].includes(kind),folder=kind==='seq'?'seq/synth/endless':(kind==='sampler'?'synth':kind)+'/test'
 const files=['two','one'].map(name=>{const path=folder+'/'+name+(json?'.json':'.aif');return {name:path.split('/').pop(),path,folder,key:'icloud/'+path,local:true,drive:'icloud',size:434}})
 const ctx={locked:()=>false,presetKind:kind,mock:false,window:{opDiskMounted:'123',mirrorMatches:new Set([files[0].path])},stars,selectedAudio:{},seqKey:'',node,$,icon:node,button:(label,onclick,c)=>Object.assign(node('button',label,c),{onclick}),search:{value:''},showPreview(){},jsonFamily:()=>json,bridge:async x=>calls.push(x),drawSamples:()=>render()}
 const {fileTable,libraryMenu,view}=vm.runInNewContext(code+';({fileTable,libraryMenu,view:familyView()})',ctx)
 function render(){libraryMenu(node(),files,'',()=>render());fileTable(list,files,()=>{},'empty')}
 render()
 const [head,first,second]=list.children
 assert.equal(first.children[2].textContent,'one')
 assert.equal(first.children[6].textContent,'icloud only')
 assert.equal(second.children[6].textContent,'on op-1')
 assert(!head.children.some(x=>x.textContent==='modified'))
 head.children[0].checked=true;head.children[0].onchange()
 assert.equal(view.picks.size,2)
 if(kind==='seq'){
  const send=()=>$('fileBatch').children.find(b=>b.textContent==='send to op-1 (2)')
  assert.equal(send().disabled,true)
  ctx.window.opDiskMounted=false
  ctx.window.mirrorMatches=null
  ctx.window.sequenceNames=()=>f=>f.page===6&&f.folder==='endless'&&f.name==='one'
  render()
  assert.equal(send().disabled,false)
  assert.equal(list.children[1].children[6].textContent,'on op-1')
  assert.equal(list.children[2].children[6].textContent,'icloud only')
  ctx.window.sequenceNames=()=>null;ctx.window.opDiskMounted='123'
  ctx.window.mirrorMatches=new Set([files[0].path])
  render()
 }
 if(!json){
  ctx.document={body:{append(){},classList:{remove(){}}}}
  ctx.stopSound=ctx.setTimeout=()=>{}
  const drag={dataTransfer:{setData(){},setDragImage(){}}}
  first.ondragstart(drag)
  assert.equal(vm.runInNewContext('draggedSounds.items.length',ctx),2)
  first.ondragend()
  view.picks.delete(files[1].key)
  first.ondragstart(drag)
  assert.equal(vm.runInNewContext('draggedSounds.items.length',ctx),1)
  first.ondragend()
  view.picks.add(files[1].key)
 }
 $('fileBatch').children[1].onclick()
 assert.equal(stars.size,2)
 view.scope='device';render()
 assert.equal(view.picks.size,1)
 assert.equal(list.children.length,2)
 assert.equal(list.children[1].children[2].textContent,'two')
 ctx.window.mirrorMatches=null;ctx.window.opDiskMounted='';render()
 assert.equal(view.scope,'')
 assert.equal(list.children[1].children[6].textContent,'offline')
}
assert(!source.includes('% smaller'))
