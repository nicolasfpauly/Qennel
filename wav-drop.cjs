const assert=require('node:assert/strict'),fs=require('node:fs'),vm=require('node:vm')
const pcm=new Float32Array(44100)
for(let i=0;i<4;i++)pcm.fill(.8,i*11025,i*11025+500)
const nodes=[],noop=()=>{}
function element(tag){
 const e={tag,style:{},dataset:{},classList:{toggle:noop,add:noop,remove:noop},
  getBoundingClientRect:()=>rect,show(){this.open=true},showModal(){this.open=true},focus:noop,remove:noop,removeEventListener:noop,addEventListener(type,fn){this[type]=fn},append:noop,setAttribute:noop,
  getContext:()=>({fillRect:noop,clearRect:noop,save:noop,restore:noop})}
 nodes.push(e);return e
}
let rect={x:232,y:140,width:480,height:600},resize
const calls=[],frames=[],panel={presetBody:element('div'),presets:element('section'),sampleFolders:element('aside'),openDig:element('button')}
const env=vm.createContext({atob,window:{addEventListener:noop,removeEventListener:noop},ResizeObserver:class{constructor(fn){resize=fn}observe(){}disconnect(){resize=null}},
 clearTimeout,bridge:async req=>{calls.push(req.dig);if(req.frame)frames.push(Array.from(req.frame))},mock:true,$:id=>panel[id],busy:false,sent:false,
 document:{body:element('body'),createElement:element,querySelector:()=>null},
 getComputedStyle:()=>({getPropertyValue:()=>''}),
 OfflineAudioContext:class{async decodeAudioData(){return {length:pcm.length,numberOfChannels:1,getChannelData:()=>pcm}}}})
vm.runInContext(fs.readFileSync('sample.js','utf8'),env)
const html=fs.readFileSync('Qennel.html','utf8')
vm.runInContext(html.slice(html.indexOf('function wavDrop('),html.indexOf('function presetFile(')),env)
const file={name:'DIG LOOP.WAV',size:44,arrayBuffer:async()=>new ArrayBuffer(44)}
async function test(){
 await env.dropFiles([{...file,name:'Artist - Test · pad 3 · 2-beat hook · 120 bpm · F.wav'}])
 assert.ok(nodes.some(e=>e.textContent==='120 bpm · 2 beat · 4 / 24 keys'))
 assert.equal(Number(nodes.filter(e=>e.type==='number')[1].value),250)
 assert.ok(nodes.some(e=>e.value==='test'))
 nodes.length=0
 await env.dropFiles([file])
 const mode=nodes.find(e=>e.tag==='select'),end=nodes.filter(e=>e.type==='number')[1]
 assert.equal(mode.selectedIndex,1)
 assert.ok(nodes.some(e=>e.textContent==='4 / 24 keys'))
 assert.ok(Number(end.value)<500)
 mode.selectedIndex=2;mode.onchange()
 assert.equal(Number(end.value),1000)
 assert.equal(nodes.find(e=>e.tag==='h2').textContent,'sampler')
 mode.selectedIndex=1;mode.onchange()
 assert.ok(nodes.some(e=>e.textContent==='4 / 24 keys'))
 nodes.length=0
 await env.dropFiles([file,file])
 assert.equal(nodes.find(e=>e.tag==='select').selectedIndex,0)
 assert.ok(nodes.some(e=>e.textContent==='2 / 24 keys'))
 for(const kind of ['drum','sampler']){
  nodes.length=0
  env.window.openSamples(null,kind,true)
  await new Promise(resolve=>setImmediate(resolve))
  const dialog=nodes.find(e=>e.tag==='dialog')
  const keyboardMode=nodes.find(e=>e.tag==='select')
  assert.equal(keyboardMode.selectedIndex,kind==='drum'?1:2)
  const key=nodes.find(e=>e.dataset.slot===5)
  const event={preventDefault:noop,stopPropagation:noop,target:{closest:()=>key},dataTransfer:{files:[file],items:[]}}
  dialog.dragover(event)
  assert.equal(event.dataTransfer.dropEffect,'copy')
  await dialog.drop(event)
  if(kind==='drum'){
   assert.equal(nodes.find(e=>e.dataset.slot===3).title,'slice 4')
   assert.equal(nodes.find(e=>e.dataset.slot===4).title,'empty')
   keyboardMode.selectedIndex=2;keyboardMode.onchange()
   assert.equal(Number(nodes.filter(e=>e.type==='number')[1].value),1000)
   keyboardMode.selectedIndex=0;keyboardMode.onchange()
   await dialog.drop(event)
  }
  assert.equal(key.title,'dig loop.wav')
  assert.equal(nodes.find(e=>e.dataset.slot===0).title,'dig loop.wav')
  assert.equal(nodes.find(e=>e.textContent==='add to queue').disabled,false)
  env.document.elementFromPoint=()=>({closest:()=>nodes.find(e=>e.dataset.slot===9)})
  env.window.sampleDrop({mode:'begin',x:40,y:60})
  await env.window.sampleDrop({mode:'file',x:40,y:60,bytes:'UklGRg=='})
  assert.equal(nodes.find(e=>e.dataset.slot===(kind==='drum'?9:0)).title,'dig.wav')
  assert.equal(dialog.open,true)
  assert.deepEqual(frames.at(-1),Object.values(rect))
  rect={...rect,width:rect.width-80,x:rect.x-12}
  resize();resize()
  assert.deepEqual(frames.at(-1),Object.values(rect))
  dialog.open=false;dialog.onclose()
  assert.equal(resize,null)
  nodes.length=0
  env.window.openSamples(null,kind,true)
  await new Promise(resolve=>setImmediate(resolve))
  assert.equal(nodes.find(e=>e.tag==='select').selectedIndex,kind==='drum'?1:2)
  const reopened=nodes.find(e=>e.tag==='dialog')
  reopened.open=false;reopened.onclose()
 }
 assert.deepEqual(calls,['open','layout','close','open','close','open','layout','close','open','close'])
 console.log('WAV drop, smart chop, full loop sampler and multi-file kit OK')
}
test().catch(e=>{console.error(e);process.exitCode=1})
