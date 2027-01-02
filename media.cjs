const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict')
const byId={},events={},window={removeEventListener(name){delete events[name]},addEventListener:(name,fn)=>events[name]=fn}
class Element{
 children=[];dataset={};style={};classList={toggle(){},add(){},remove(){},contains(){return false}}
 focus(){}
 select(){}
 replaceWith(next){const parent=this.parentElement;parent.children[parent.children.indexOf(this)]=next;next.parentElement=parent}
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
const context={icon:()=>new Element(),window,btoa,AudioContext:class{async decodeAudioData(){return {duration:1,numberOfChannels:1,sampleRate:44100,getChannelData:()=>new Float32Array(44100)}}},document:{createElement:()=>new Element(),querySelector:()=>null},$,mock:true,inventory:null,matchMedia:()=>({addEventListener(){}}),getComputedStyle:()=>({color:'black'}),setInterval(){},bridge(){throw Error('demo hit native bridge')},confirmAction:async()=>true}
const htmlLabels=fs.readFileSync('Qennel.html','utf8')
vm.runInNewContext(htmlLabels.slice(htmlLabels.indexOf('function displayLabel('),htmlLabels.indexOf('function node(tag,')),context)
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
 window.diskTab('library')
 assert.equal(find('library','dmLane').length,0)
 assert.equal(find('library','fileSources').length,1)
 for(const label of ['all sounds','favourites','on device','duplicates'])assert.ok(flatten(find('library','fileSources')[0]).some(e=>e.textContent===label))
 assert.ok(find('library','dmEntry').length>0)
 const libraryFolder=name=>find('library','dmFolder').find(e=>e.textContent===name).onclick()
 libraryFolder('recordings')
 const before=find('library','dmEntry').length
 libraryFolder('clips')
 const pair=find('library','dmEntry').slice(0,2)
 for(const row of pair){const box=row.children[0];box.checked=true;box.onchange()}
 context.document.body=new Element()
 Element.prototype.remove=()=>{}
 context.document.elementFromPoint=()=>({closest:()=>({dataset:{folder:'recordings'},classList:{add(){},remove(){}}})})
 pair[1].onmousedown({button:0,target:{closest:()=>null},clientX:20,clientY:40})
 events.mousemove({buttons:1,clientX:42,clientY:40,preventDefault(){}})
 await events.mouseup({preventDefault(){}})
 libraryFolder('recordings')
 assert.equal(find('library','dmEntry').length,before+2)
 const key=key=>({key,preventDefault(){},stopPropagation(){}})
 const first=find('library','dmName')[0]
 first.ondblclick()
 const input=find('library','dmRename')[0]
 assert.ok(input.value)
 input.onkeydown(key('Escape'))
 assert.equal(find('library','dmRename').length,0)
 first.onkeydown(key('Enter'))
 const rename=find('library','dmRename')[0]
 rename.value='../invalid'
 rename.onkeydown(key('Enter'))
 assert.equal(find('library','dmRename').length,1)
 rename.value='newclip'
 await rename.onkeydown(key('Enter'))
 assert.ok(find('library','dmName').some(label=>label.title.startsWith('newclip.wav ·')))
 assert.ok(!flatten($('library')).some(e=>e.textContent==='rename…'))
 window.diskTab('plugins')
 context.mock=false
 const originalMethods={...Object.getOwnPropertyDescriptors(Element.prototype)}
 const transfers=[]
 $('openDig').hidden=false
 context.ResizeObserver=class{observe(){} disconnect(){}}
 Element.prototype.addEventListener=Element.prototype.removeEventListener=()=>{}
 Element.prototype.getBoundingClientRect=()=>({x:0,y:0,left:0,top:0,bottom:30,width:90,height:30})
 Element.prototype.querySelectorAll=function(query){return query==='[data-folder]'?flatten(this).filter(e=>e.dataset.folder):[]}
 Element.prototype.querySelector=function(query){return query.endsWith('.num')?flatten(this).find(e=>e.className==='num'):null}
 context.bridge=async msg=>{
  if(msg.diskMedia==='scan')return {rows:[],folders:['clips','loops','recordings','files','files/sub']}
  transfers.push(msg)
  if(msg.diskMedia==='saveDig')return msg.name
  if(msg.diskMedia==='drop'&&msg.folder==='clips')throw Error('too long')
 }
 window.diskTab('library')
 await new Promise(resolve=>setImmediate(resolve))
 find('library','dmDig')[0].onclick()
 const targets=transfers.at(-1).libraryTargets
 assert.ok(targets['files/sub']&&targets.digs&&targets.clips&&targets.recordings&&!targets.loops)
 const wav={mode:'file',bytes:'sample',name:'very long clip.wav',folder:'files/sub'}
 await window.sampleDrop(wav)
 await window.sampleDrop({...wav,name:'very long test.wav'})
 assert.deepEqual(transfers.filter(x=>x.diskMedia).map(x=>[x.diskMedia,x.name,x.folder]),[
  ['saveDig',wav.name,undefined],['drop','verylong.wav','files/sub'],
  ['saveDig','very long test.wav',undefined],['drop','verylon2.wav','files/sub']])
 await window.sampleDrop({...wav,folder:'clips'})
 assert.match($('dmNotice').textContent,/saved in digs · clips failed/)
 await window.sampleDrop({...wav,folder:'digs'})
 assert.equal(transfers.at(-1).diskMedia,'saveDig')
 window.diskTab('plugins')
 assert.equal(window.sampleDrop,undefined)
 assert.equal(transfers.at(-1).dig,'close')
 for(const key of Object.keys(Element.prototype))if(!originalMethods[key])delete Element.prototype[key]
 Object.defineProperties(Element.prototype,originalMethods)
 delete context.ResizeObserver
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
