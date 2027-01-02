const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm')
const html=fs.readFileSync('Qennel.html','utf8')
assert.deepEqual([...html.matchAll(/<button data-kind=(\w+) aria-pressed=/g)].map(m=>m[1]),['synth','drum','sampler','fx','lfo','seq'])
const parse=vm.runInNewContext(html.slice(html.indexOf(' function sequenceJSON('),html.indexOf(' function sequenceEditor('))+';sequenceJSON')
const check=(pattern,type='endless',name='test')=>parse(JSON.stringify({name,kind:'seq-drum',type,pattern}))
const end='E1;24,50,0,0,0;0:1.3:1/x;'
assert.equal(check(end).pattern,end)
const finger='F1;50,0'+',16'.repeat(14)+';'+'FF'.repeat(896)
assert.equal(check(finger,'finger').pattern,finger)
for(const row of [end.replace('24','23'),end.replace('0:1','128:1'),end+'00',end.replace('x','x/'.repeat(129))])assert.throws(()=>check(row))
assert.throws(()=>check(end,'endless','../unsafe'))
assert.throws(()=>check(finger.slice(0,-1),'finger'))
assert.throws(()=>check(finger.replace('FF','80'),'finger'))
for(const presetKind of ['fx','lfo','seq']){
 const elements={}
 const node=(tag,textContent)=>({textContent,setAttribute(k,v){this[k]=v},dataset:{},children:[],append(...items){this.children.push(...items)},replaceChildren(...items){this.children=items},querySelector(){},querySelectorAll(){return []}})
 const $=id=>elements[id]??=node()
 const folder=presetKind==='seq'?'seq/drum/finger':presetKind+'/test'
 const example={name:'test.json',path:folder+'/test.json',folder,ext:'json',key:'test',date:0}
 let preview
 const ctx={stars:new Set(),window:{},chopsError:'',sequenceEditor(){throw Error('unexpected editor')},presetKind,node,$,jsonFamily:()=>true,locked:()=>false,mock:false,loadingChops:false,folders:{[presetKind]:'/icloud'},cloudDirs:[folder],chops:[example,{...example,path:'other/test.json'}],searchLabel:String,search:{value:''},button:(label,onclick)=>Object.assign(node('button',label),{onclick}),icon:node,selectedAudio:{},showPreview:r=>preview=r}
 vm.runInNewContext(html.slice(html.indexOf(' const demoSequences=[]'),html.indexOf(' function sequenceJSON('))+';seqIndex=[chops[0]];'+html.slice(html.indexOf(' function drawSamples(){'),html.indexOf(' function draw(){',html.indexOf(' function drawSamples(){')))+';drawSamples()',ctx)
 assert.equal($('sampleList').children.length,2)
 if(presetKind==='seq'){
  assert.equal($('seqDock').children.length,0)
  assert.equal($('sampleList').children[1]['aria-pressed'],'false')
  assert.equal($('sampleFolders').children.filter(e=>e?.children?.length===2).length,4)
 }
 assert.equal(preview,presetKind==="seq"?null:example)
}
const {seqEncode,seqModel}=vm.runInNewContext(html.slice(html.indexOf(' function sequenceJSON('),html.indexOf(' function sequenceEditor('))+';({seqEncode,seqModel})')
for(const obj of [check(end+'0164037F00000000'),check(finger,'finger')]){
 const m=seqModel(obj)
 assert.equal(seqEncode(m,obj.kind,obj.name).pattern,obj.pattern)
 if(obj.type==='finger'){
  m.steps[447].push({key:53},{key:76})
  assert.ok(seqEncode(m,obj.kind,obj.name).pattern.endsWith('354C'))
 }else{
  m.steps[0].shift()
  assert.ok(seqEncode(m,obj.kind,obj.name).pattern.endsWith('037F000000000000'))
 }
}
{
 let dock
 const node=(tag,textContent,c)=>({querySelectorAll(){return []},tag,textContent,c,style:{setProperty(k,v){this[k]=v}},children:[],append(...items){this.children.push(...items)},replaceChildren(...items){this.children=items},setAttribute(k,v){this[k]=v},focus(){},showModal(){}})
 dock=node('div');const context={mock:true,$:()=>dock,node,button:(label,onclick)=>Object.assign(node('button',label),{onclick}),document:{body:{append(d){dialog=d}}}}
 vm.runInNewContext(html.slice(html.indexOf(' function sequenceJSON('),html.indexOf(' function jsonFamily('))+";sequenceEditor(null,'seq/synth/endless')",context)
 const [head,,grid]=dock.children[0].children
 const controls=head.children[1]
 assert.equal(grid.style['--steps'],'16')
 const steps=controls.children[0].children[0];steps.value='32';steps.onchange()
 assert.equal(grid.style['--steps'],'32')
 assert.ok(grid.children.some(c=>c.title==='step 32 · F3'))
 const cell=()=>grid.children.find(c=>c.title==='step 1 · F3')
 assert.equal(cell()['aria-pressed'],'false')
 cell().onclick()
 assert.equal(cell()['aria-pressed'],'true')
 vm.runInNewContext("sequenceEditor(null,'seq/drum/finger')",context)
 const [,banks,board,,foot]=dock.children[0].children
 assert.equal(banks.children.length,2)
 for(const side of banks.children)assert.equal(side.children.length,8)
 assert.equal(banks.children[0].children[1]['aria-pressed'],'true')
 banks.children[1].children[7].onclick()
 assert.equal(banks.children[1].children[7]['aria-pressed'],'true')
 const pad=()=>board.children[1].children[0]
 assert.equal(pad()['aria-pressed'],'false')
 pad().onclick()
 assert.equal(pad()['aria-pressed'],'true')
 foot.children[1].onclick()
 assert.equal(pad()['aria-pressed'],'false')
}
async function driveTest(){
 const elements={}
 const node=(tag,textContent,c)=>({dataset:{},querySelectorAll(){return []},tag,textContent,c,style:{setProperty(k,v){this[k]=v}},children:[],append(...items){this.children.push(...items)},replaceChildren(...items){this.children=items},setAttribute(k,v){this[k]=v},querySelector(){}})
 const $=id=>elements[id]??=node()
 const row={name:'one.json',path:'seq/synth/endless/one.json',folder:'seq/synth/endless'}
 let connected=true
 const ctx={stars:new Set(),window:{},presetKind:'seq',mock:false,node,$,locked:()=>false,searchLabel:String,search:{value:''},button:(label,onclick)=>Object.assign(node('button',label),{onclick}),icon:node,showPreview(){},msg(e){throw Error(e)},bridge:async req=>{
  if(req.cloudAudio==='read')return {source:JSON.stringify({kind:'seq-synth',name:'one',type:'endless',pattern:end})}
  if(req.cloud)return {files:[row]}
  return connected?{mounted:'123',files:[row]}:{mounted:'',files:[]}
 }}
 vm.runInNewContext(html.slice(html.indexOf(' const demoSequences=[]'),html.indexOf(' function jsonFamily('))+";function drawSamples(){drawSequenceList($('tree'),$('list'))}",ctx)
 await ctx.window.sequenceRefresh()
 assert.equal($('list').children.length,2,'one merged sequence row')
 assert.equal($('seqDock').children.length,0)
 await $('list').children[1].onclick()
 assert.equal($('seqDock').children[0].children[2].className,'sqGrid')
 connected=false
 await ctx.window.sequenceRefresh()
 assert.equal($('list').children.length,2)
 await $('tree').children.flatMap(e=>e?.children||[]).find(b=>b['aria-label']==='new drum finger sequence').onclick()
 assert.equal($('seqDock').children[0].children[2].className,'fingerBoard')
}
driveTest().catch(e=>{console.error(e);process.exitCode=1})
const audioTree=vm.runInNewContext(html.slice(html.indexOf(' function audioTree('),html.indexOf(' let cloudDirs='))+';audioTree')
const files=['DIG Chops/one.wav','DIG Chops/two/three.aif','synth/sampler/sound.aif','drum/kits/kit.aif','fx/one.json','seq/foo.wav','other.json','root.wav'].map(path=>({path,ext:path.split('.').pop()}))
for(const kind of ['drum','sampler']){
 const paths=audioTree(files,kind)
 assert.equal(paths.get('').rows.length,2)
 assert(!paths.get('').rows.some(r=>r.path.startsWith('DIG Chops/')))
 assert.equal(paths.get('DIG Chops').rows.length,2)
 assert.equal(paths.get('DIG Chops/two').rows.length,1)
 assert.equal(paths.has('synth'),kind==='sampler')
 assert.equal(paths.has('drum'),kind==='drum')
}
