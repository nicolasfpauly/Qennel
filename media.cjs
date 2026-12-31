const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const byId={},events={},window={removeEventListener(name){delete events[name]},addEventListener:(name,fn)=>events[name]=fn}
class Element{
 children=[];dataset={};style={};classList={toggle(){},contains(){return false}}
 set id(id){byId[id]=this}
 append(child){child.parentElement=this;this.children.push(child)}
 replaceChildren(){this.children=[]}
 setAttribute(){}
 getContext(){return {scale(){},fillRect(){},beginPath(){},moveTo(){},lineTo(){},stroke(){},arc(){},fill(){}}}
 get clientHeight(){return 70}
 querySelectorAll(){return []}
 querySelector(){return null}
 get clientWidth(){return 100}
}
const $=id=>byId[id]??=new Element()
const context={window,btoa,AudioContext:class{async decodeAudioData(){return {duration:1,numberOfChannels:1,sampleRate:44100,getChannelData:()=>new Float32Array(44100)}}},document:{createElement:()=>new Element(),querySelector:()=>null},$,mock:true,inventory:null,matchMedia:()=>({addEventListener(){}}),getComputedStyle:()=>({color:'black'}),setInterval(){},bridge(){throw Error('demo hit native bridge')},confirmAction:async()=>true}
vm.runInNewContext(fs.readFileSync('media.js','utf8').replace(' window.diskActive=', ' window.editPCM=renderEdit;window.lights=tapeLights;window.ink=audioInk;window.splitters=splitters;window.compactClip=compactClip;window.dimensions=dimensions;window.bins=peakCache;window.testContour=contour;window.diskActive='),context)
const flatten=e=>[e,...e.children.flatMap(flatten)]
const find=(name,c)=>flatten($(name)).filter(e=>e.className===c)
async function test(){
 assert.equal(window.compactClip(43.99),true)
 assert.equal(window.compactClip(44),false)
 assert.equal(window.compactClip(45),false)
 assert.equal(window.ink(false,true),'#1458cf')
 assert.equal(window.ink(true,true),'#4d9eff')
 const active=new Set()
 const lights=window.lights([[0,10],[4,7],[5,20],[5,15],[10,16]].map(([start,end],i)=>({
  start,end,lane:i%4,lit:false,button:{classList:{toggle(name,on){assert.equal(name,'sounding');if(on)active.add(i);else active.delete(i)}}}
 })))
 lights(5);assert.deepEqual([...active],[0,1,2,3])
 lights(7);assert.deepEqual([...active],[0,2,3])
 lights(10);assert.deepEqual([...active],[2,3,4])
 lights(0);assert.deepEqual([...active],[0])
 lights(-1,true);assert.equal(active.size,0)
 const edges=window.testContour([0,0,0,0,0,1,0,0,0,0],0,2560,10)
 assert.deepEqual(Array.from(edges),[0,0,0,0,0,0,12/256,244/256,1,1])
 assert.deepEqual(Array.from(window.testContour([.0625,-1],0,512,4)),[.5,.5,null,null])
 window.diskTab('audio')
 assert.equal(find('audio','dmLane').length,4)
 assert.equal(find('audio','dmClip').length,19)
 find('audio','dmClip')[1].onclick({stopPropagation(){}})
 assert.equal($('tapeClock').textContent,'0:09 / 1:00')
 assert.equal($('libraryClock').textContent,'0:00 / 0:07')
 const root=()=>flatten($('audio')).find(e=>e.textContent==='library').onclick()
 assert.equal(find('audio','dmEntry').length,15)
 assert.ok(find('audio','dmEntry').some(r=>r.dataset.path==='files/field/london'))
 for(const w of [742,940,1440])for(const h of [550,810,1080])for(const ratio of [[0,0,0],[.95,.9,.99],[.1,.01,.01]]){
  const d=window.dimensions(w,h,ratio)
  assert.ok(d.side>=130&&d.preview>=270&&w-d.preview-d.side>=245&&d.space-4*d.track>=206)
 }
 const folder=name=>find('audio','dmFolder').find(e=>e.textContent===name).onclick()
 folder('clips')
 assert.equal(find('audio','dmEntry').length,5)
 await flatten($('audio')).find(e=>e.textContent==='delete…').onclick()
 assert.equal(find('audio','dmEntry').length,4)
 folder('files')
 assert.equal(find('audio','dmEntry').length,4)
 const search=flatten($('audio')).find(e=>e.type==='search')
 search.value='barbican';search.oninput()
 assert.equal(find('audio','dmEntry').length,0)
 root()
 assert.equal(find('audio','dmEntry').length,14)
 search.value='london';search.oninput()
 assert.equal(find('audio','dmEntry').length,1)
 folder('files')
 folder('field')
 folder('london')
 assert.equal(find('audio','dmEntry').length,1)
 assert.equal(find('audio','dmEntry')[0].children[1].textContent,'thames.wav')
 const drop={preventDefault(){},stopImmediatePropagation(){},target:{closest:()=>({dataset:{folder:'files/field/london'}})},dataTransfer:{files:[{name:'test.wav',size:88244,arrayBuffer:async()=>new ArrayBuffer(1)}]}}
 await events.drop(drop)
 assert.equal(find('audio','dmEntry').length,2)
 await events.drop(drop)
 assert.equal(find('audio','dmEntry').length,2)
 let request
 context.bridge=async msg=>{request=msg}
 find('audio','dmEntry')[0].onmousedown({button:0,target:{closest:()=>null},clientX:20,clientY:40})
 events.mousemove({buttons:1,clientX:42,clientY:40,preventDefault(){}})
 assert.equal(request.diskMedia,'drag')
 assert.equal(request.name,'test.wav')
 assert.equal(Buffer.from(request.demoWav,'base64').length,88244)
 folder('loops')
 assert.equal(find('audio','dmEntry').length,3)
 window.diskTab('plugins')
 assert.equal(window.diskActive(),'')
 context.atob=atob
 context.mock=false
 const rows=[1,2,3,4].map(id=>({id:String(id),group:'tape',frames:512,rate:44100}))
 const calls=[]
 context.bridge=async msg=>{
  if(msg.diskMedia==='scan')return {rows,markers:[],indexed:false,folders:[],clips:[]}
  assert.equal(msg.diskMedia,'peaks')
  const done=calls.length>=4
  calls.push(msg)
  return {done,progress:done?1:.5,bin:done?1:0,peaks:done?'AAA=':'/38='}
 }
 $('audio').querySelectorAll=tag=>tag==='canvas'?flatten($('audio')).filter(c=>c._wave):[]
 window.diskTab('audio')
 await new Promise(setImmediate)
 assert.deepEqual(calls.map(c=>c.id),['1','2','3','4','1','2','3','4'])
 for(const row of rows)assert.deepEqual([...window.bins.get(row.id)],[1,0])
 assert.equal($('tapeWaveStatus').textContent,'raw tracks')
 let release
 const bridge=context.bridge
 context.bridge=msg=>msg.diskMedia==='scan'?bridge(msg):new Promise(resolve=>{assert.ok(msg.force);release=resolve})
 await flatten($('audio')).find(e=>e.textContent==='refresh').onclick()
 window.diskTab('plugins')
 release({done:true,bin:0,peaks:'/38='})
 await new Promise(setImmediate)
 assert.equal(window.bins.size,0)
 let cleared=0,prevented=0,stored=0
 window.getSelection=()=>({removeAllRanges(){cleared++}})
 window.innerHeight=850
 context.requestAnimationFrame=()=>1
 context.bridge=async msg=>{if(msg.audioLayout.length===3)stored++}
 const dock=new Element(),pane=new Element()
 Object.defineProperty(dock,'clientWidth',{value:1080})
 dock.getBoundingClientRect=()=>({})
 dock.style.setProperty=pane.style.setProperty=()=>{}
 window.splitters(pane,dock)
 for(const [i,handle] of dock.children.entries()){
  handle.focus=handle.setPointerCapture=()=>{}
  handle.hasPointerCapture=()=>true
  handle.onpointerdown({button:0,clientX:40,clientY:45,preventDefault(){prevented++}})
  assert.equal(handle.dataset.drag,'true')
  handle.onpointermove({clientX:72,clientY:53})
  handle[['onpointerup','onpointercancel','onlostpointercapture'][i]]()
  handle.onlostpointercapture()
  assert.equal(handle.dataset.drag,undefined)
 }
 assert.equal(prevented,3);assert.equal(cleared,6);assert.equal(stored,3)
 console.log('Resize selection suppression, cancellation and release OK')
 console.log('Progressive four-lane audio, refresh and stale replies OK')
 console.log('Audio timeline, library, nested folders and clip selection OK')
}
test().catch(e=>{console.error(e);process.exitCode=1})
{
 const a=[0,1,2,3,4,5],opt={start:1,end:5,pitch:0,reverse:true}
 assert.deepEqual([...window.editPCM(a,1,opt)],[4,3,2,1])
 assert.deepEqual([...window.editPCM(a,1,{...opt,fadeIn:1,fadeOut:1})],[0,3,2,0])
 assert.deepEqual([...window.editPCM(a,1,{...opt,pitch:12,reverse:false})],[1,3])
 assert.throws(()=>window.editPCM(a,1,{...opt,end:0}))
}
