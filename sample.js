// The OP-1 drum engine addresses twelve seconds of mono PCM in Q31.
// The end is inclusive. Unmapped keys point to a reserved silent region.
;(()=>{
 const hz=44100,limit=12*hz,scale=2147483648,keys='awsedrfgyhuj'.split('')
 const repeat=n=>Array(24).fill(n),blank=()=>repeat(null)
 const marker=i=>2*Math.floor(i*scale/limit/2)
 const frame=x=>Math.round(x/scale*limit)
 const valid=(b,msg)=>{if(!b)throw Error(msg)}
 function layout(slots,synth,fit){
  const list=synth?[slots[0]]:slots
  const gap=!synth&&list.includes(null)?128:0
  const capacity=(synth?limit/2:limit)-gap
  const sizes=list.map(s=>s?s.hi-s.lo:0)
  const total=n=>sizes.reduce((a,b)=>a+Math.min(n,b),0)
  const raw=total(Infinity)
  let max=Infinity
  if(fit&&raw>capacity){
   let lo=0,hi=capacity+1
   while(hi-lo>1){let mid=Math.floor((hi+lo)/2);if(total(mid)>capacity)hi=mid;else lo=mid}
   max=lo
  }
  return {sizes:sizes.map(n=>Math.min(n,max)),raw,gap,capacity,used:total(max)}
 }
 function hit(s,n){
  const a=s.audio.slice(s.lo,s.lo+n)
  if(n<s.hi-s.lo){const fade=Math.min(220,Math.floor(n/4));for(let i=0;i<fade;i++)a[n-1-i]*=i/fade}
  return a
 }
 function build(slots,synth,fit,name){
  valid(/^[a-z0-9 _-]{1,24}$/.test(name)&&name.trim()===name,'name · use 1–24 letters, numbers, spaces, - or _')
  const {sizes,gap,used,capacity}=layout(slots,synth,fit)
  valid(used&&used<=capacity,'trim samples or enable fit')
  const common={name,octave:0,fx_active:false,fx_type:'delay',fx_params:[9000,14000,8000,12000,0,0,0,0],lfo_active:false,lfo_type:'tremolo',lfo_params:[16000,0,0,16000,0,0,0,0]}
  const patch=synth?{...common,type:'sampler',synth_version:1,base_freq:261.625565,adsr:[64,1088,0,6080,4000,64,4000,4000],knobs:[0,0,32767,32767,12000,0,0,13551]}:
   {...common,type:'drum',drum_version:2,dyna_env:[0,8192,0,21248,0,0,0,0],volume:repeat(8192),reverse:repeat(8192),playmode:repeat(8192),pitch:repeat(0),start:repeat(marker(used)),end:repeat(marker(used+gap-1))}
  const pcm=new Float32Array(used+gap)
  let pos=0
  sizes.forEach((n,i)=>{
   if(!n)return
   pcm.set(hit(slots[i],n),pos)
   if(!synth){patch.start[i]=marker(pos);patch.end[i]=marker(pos+n-1)}
   pos+=n
  })
  const head=Uint8Array.from(atob(soundRow(patch).data),c=>c.charCodeAt(0))
  const bytes=new Uint8Array(head.length+pcm.length*2),v=new DataView(bytes.buffer)
  bytes.set(head);v.setUint32(4,bytes.length-8);v.setUint32(34,pcm.length);v.setUint32(head.length-12,8+pcm.length*2)
  for(let i=0;i<pcm.length;i++)v.setInt16(head.length+2*i,Math.max(-32768,Math.min(32767,Math.round(pcm[i]*32768))),true)
  importAif(name+'.aif',bytes)
  return {name:name+'.aif',bytes}
 }
 function metadata(bytes){
  const v=new DataView(bytes.buffer,bytes.byteOffset,bytes.length),tag=i=>String.fromCharCode(...bytes.subarray(i,i+4))
  if(tag(0)!=='FORM')return
  for(let pos=12;pos+8<=bytes.length;){
   const end=pos+8+v.getUint32(pos+4)
   valid(end<=bytes.length,'invalid aiff')
   if(tag(pos)==='APPL'&&tag(pos+8)==='op-1'&&end-pos<65536){
    return JSON.parse(new TextDecoder().decode(bytes.subarray(pos+12,end)).replace(/[\s\0]+$/,''))
   }
   pos=end+(end&1)
  }
 }
 function unpack(audio,p){
  valid(p.type==='drum'&&p.start?.length===24&&p.end?.length===24,'expected a 24-key op-1 drum kit')
  return p.start.map((a,i)=>{
   const lo=frame(a),hi=frame(p.end[i])+1
   if(hi<=lo+1)return null
   valid(Number.isInteger(lo)&&Number.isInteger(hi)&&lo>=0&&hi<=audio.length+2,'unsupported kit markers')
   if(hi-lo===128&&hi===audio.length&&!audio.subarray(lo,hi).some(Boolean))return null
   return {audio,name:'hit '+(i+1),lo,hi:Math.min(hi,audio.length)}
  })
 }
 function slice(s){
  const peaks=[],step=220
  let top=0,level=0
  for(let i=s.lo;i<s.hi;i+=step){
   let power=0
   for(let j=i;j<Math.min(s.hi,i+step);j++)power+=s.audio[j]**2
   const rms=Math.sqrt(power/step)
   if(rms>level*2.1&&rms>.002)peaks.push([Math.max(s.lo,i-66),rms-level])
   top=Math.max(top,rms);level=Math.max(level*.84,rms)
  }
  const points=[]
  for(const [at,strength] of peaks.sort((a,b)=>b[1]-a[1])){
   if(points.length===24||strength<top*.045)break
   if(points.every(t=>Math.abs(t-at)>hz*.06))points.push(at)
  }
  valid(points.length>1,'no distinct hits found · try another loop')
  points.sort((a,b)=>a-b)
  return blank().map((_,i)=>i<points.length?{audio:s.audio,lo:points[i],hi:points[i+1]||s.hi,name:'slice '+(i+1)}:null)
 }
 if(typeof window==='undefined')return
 if(typeof bytes64==='function'){
  window.sessionKit=async args=>{
   const {samples}=await fw('prepare_audio_samples',args.id,{paths:args.paths})
   const slots=blank()
   samples.forEach((raw,i)=>{
    const pcm=Uint8Array.from(from64(raw))
    const audio=Float32Array.from(new Int16Array(pcm.buffer),x=>x/32768)
    slots[i]={audio,lo:0,hi:audio.length}
   })
   const plan=layout(slots,false,!!args.fit)
   const file=build(slots,false,!!args.fit,args.name)
   const result=await fw('store_audio_kit','',{name:file.name,bytes:bytes64(Array.from(file.bytes))})
   return {...result,sourceFrames:plan.raw,frames:plan.used,shortened:plan.used<plan.raw}
  }
  return
 }
 const decode=async data=>{
  const ctx=new OfflineAudioContext(1,1,hz)
  const buf=await ctx.decodeAudioData(data)
  valid(buf.length<=hz*90,'use a sample under 90 seconds')
  const a=new Float32Array(buf.length)
  for(let k=0;k<buf.numberOfChannels;k++){
   const ch=buf.getChannelData(k)
   for(let i=0;i<a.length;i++)a[i]+=ch[i]/buf.numberOfChannels
  }
  return a
 }
 const demo=()=>blank().map((_,i)=>{
  if(i>=8)return null
  const a=new Float32Array([18000,10000,14000,5000][i%4])
  let seed=i+1
  for(let j=0;j<a.length;j++){
   const t=j/hz,noise=((seed=seed*16807%2147483647)/1073741824-1)
   a[j]=.7*Math.exp(-6*j/a.length)*(i%2?noise:Math.sin(6.283*(t*(48+i*22)+2*(1-Math.exp(-t*85)))))
  }
  return {audio:a,name:['kick','snare','tom','hat','low','clap','rim','air'][i],lo:0,hi:a.length}
 })
 const drafts=new Map()
 window.openSamples=function(source){
  if($('sampleStudio'))return
  const d=document.createElement('dialog');d.id='sampleStudio';document.body.append(d)
  const el=(parent,type,text='',cls='')=>{const e=document.createElement(type);e.textContent=text;e.className=cls;parent.append(e);return e}
  const button=(p,t,fn,c)=>{const b=el(p,'button',t,c);b.onclick=fn;return b}
  const line=()=>el(d,'div','','ssLine')
  d.addEventListener('click',e=>{
   if((locked||recording)&&e.target!==close&&!(recording&&e.target===mic)){e.preventDefault();e.stopImmediatePropagation()}
  },true)
  const draft=drafts.get(mock)||{slots:mock?demo():blank(),name:mock?'demo kit':'new kit',synth:false,fit:false,idx:0}
  const demoMode=mock
  let {slots,synth,fit,idx}=draft,history=[],ctx,playing,drag=-1,recording=false,timer,locked=false
  const head=line();el(head,'h2','sample studio')
  const mode=el(head,'select')
  for(const t of ['drum set','synth sampler'])el(mode,'option',t)
  mode.selectedIndex=+synth
  const name=el(head,'input');name.value=draft.name;name.maxLength=24;name.setAttribute('aria-label','preset name')
  const close=button(head,'close',()=>d.close(),'ssPush')
  const bar=line(),picker=el(d,'input');picker.type='file';picker.multiple=true;picker.accept='.aif,.aiff,.aifc,.wav,.mp3';picker.hidden=true
  button(bar,'+ import',()=>picker.click())
  const mic=button(bar,'● record',()=>task(async()=>{
   if(recording){
    clearTimeout(timer);recording=false;mic.textContent='● record'
    const raw=await bridge({sampleStudio:'stop'})
    valid(raw,'no recording')
    const audio=await decode(Uint8Array.from(atob(raw),c=>c.charCodeAt(0)).buffer)
    add([{audio,name:'recording',lo:0,hi:audio.length}])
   }else{
    await bridge({sampleStudio:'record'})
    if(!d.open)return
    recording=true;mic.textContent='■ stop recording';timer=setTimeout(()=>mic.click(),12000)
    say('recording · up to 12 s')
   }
  }))
  mic.classList.add('ssMic')
  const split=button(bar,'auto slice',()=>task(()=>{
   const parts=slice(slots[idx]);remember();slots=parts;idx=0;synth=false;fit=false;draw();say('split into '+slots.filter(Boolean).length+' hits · undo to restore')
  }))
  const undo=button(bar,'undo',()=>{const prev=history.pop();if(prev){({slots,idx,synth,fit}=prev);name.value=prev.name;draw()}})
  button(bar,'clear',()=>{remember();slots=blank();idx=0;fit=false;draw();say('cleared · undo to restore')})
  const meter=el(bar,'span','','ssPush')
  const label=el(bar,'label'),check=el(label,'input');check.type='checkbox';label.append(' fit')
  check.onchange=()=>{fit=check.checked;draw()}
  const lineMeter=el(d,'div','','ssMeter'),fill=el(lineMeter,'div')
  const keysPanel=el(d,'div','','ssKeyboard'),pads=[]
  const detail=line(),sampleName=el(detail,'strong')
  const play=button(detail,'▷ play',()=>preview(idx))
  button(detail,'stop',()=>stop())
  const trim=['in','out'].map(t=>{const l=el(detail,'label',t+' · ms '),e=el(l,'input');e.type='number';e.min=0;e.step=.1;return e})
  const remove=button(detail,'remove',()=>{remember();slots[idx]=null;draw()})
  const canvas=el(d,'canvas');canvas.height=240;canvas.width=1920
  const foot=line(),status=el(foot,'span','','ssStatus')
  function say(t){status.textContent=t}
  function save(queue){task(async()=>{
   const file=build(slots,synth,fit,name.value.trim().toLowerCase())
   if(queue){queueAif([file]);d.close();return}
   let str=''
   for(let i=0;i<file.bytes.length;i+=16384)str+=String.fromCharCode(...file.bytes.subarray(i,i+16384))
   if(await bridge({sampleStudio:'export',bytes:btoa(str),name:file.name.slice(0,-4)}))say(file.name+' · saved and verified')
  })}
  const saveBtn=button(foot,'export .aif ↗',()=>save(false),'ssPush')
  const queue=button(foot,'add to queue',()=>save(true),'black')
  function remember(){
   history.push({slots:slots.slice(),idx,synth,fit,name:name.value})
   if(history.length>6)history.shift()
  }
  function stop(){playing?.stop();playing=null;pads.forEach(p=>p.classList.remove('playing'))}
  function draw(){
   const plan=layout(slots,synth,fit),s=slots[idx]
   mode.selectedIndex=+synth;check.checked=fit
   const excess=plan.raw>plan.capacity
   meter.textContent=(fit&&excess?(plan.raw/hz).toFixed(2)+' → ':'')+(plan.used/hz).toFixed(2)+' / '+(synth?6:12)+' s'+(excess&&!fit?' · over limit':'')
   fill.style.width=Math.min(100,100*plan.used/plan.capacity)+'%'
   fill.classList.toggle('over',excess&&!fit)
   pads.forEach((p,i)=>{
    const slot=synth?slots[0]:slots[i]
    p.classList.toggle('assigned',!!slot);p.classList.toggle('chosen',i===idx&&!synth)
    p.title=slot?.name||'empty';p.setAttribute('aria-label','key '+(i+1)+' · '+p.title)
   })
   undo.disabled=!history.length;saveBtn.disabled=queue.disabled=!plan.used||plan.used>plan.capacity
   split.disabled=remove.disabled=play.disabled=!s
   trim.forEach((e,i)=>{e.disabled=!s;e.value=s?((i?s.hi:s.lo)*1000/hz).toFixed(2):''})
   const n=plan.sizes[idx]
   sampleName.textContent=(synth?'sampler':'key '+(idx+1))+' / '+(s?s.name+(n<s.hi-s.lo?' · fitted '+Math.round(n*1000/hz)+' ms':''):'empty')
   const g=canvas.getContext('2d'),w=canvas.width,h=canvas.height
   g.clearRect(0,0,w,h)
   if(!s)return
   const a=s.audio,scale=w/a.length
   g.fillStyle=getComputedStyle(d).getPropertyValue('--blue').trim()||'#2762dc'
   g.globalAlpha=.12;g.fillRect(s.lo*scale,0,n*scale,h);g.globalAlpha=1
   for(let x=0;x<w;x+=2){
    let peak=0
    for(let i=Math.floor(x/scale);i<Math.min(a.length,(x+2)/scale);i++)peak=Math.max(peak,Math.abs(a[i]))
    g.globalAlpha=x>=s.lo*scale&&x<(s.lo+n)*scale?1:.28
    g.fillRect(x,h*(1-peak)/2,2,Math.max(2,h*peak))
   }
   g.globalAlpha=1;for(const v of [s.lo,s.lo+n])g.fillRect(Math.min(w-4,v*scale),0,4,h)
  }
  function bounds(lo,hi){
   const s=slots[idx]
   if(!s||lo<0||hi<=lo||hi>s.audio.length||!Number.isFinite(lo+hi)){draw();say('check in and out points');return}
   remember();slots[idx]={...s,lo,hi};draw()
  }
  trim.forEach(e=>e.onchange=()=>bounds(...trim.map(t=>t.value?Math.round(+t.value*hz/1000):NaN)))
  canvas.onclick=e=>{
   const s=slots[idx];if(!s||locked||recording)return
   const at=Math.round(e.offsetX/canvas.clientWidth*s.audio.length)
   if(e.shiftKey)bounds(s.lo,at);else bounds(at,s.hi)
  }
  canvas.title='click for in · shift + click for out'
  function task(fn){
   if(locked)return
   locked=true;stop();d.classList.add('ssBusy')
   return Promise.resolve().then(fn).catch(e=>say(e.message)).finally(()=>{locked=false;d.classList.remove('ssBusy');d.classList.toggle('ssRec',recording)})
  }
  async function preview(i){
   if(locked||recording)return
   stop();if(!synth)idx=i;draw()
   const s=slots[idx];if(!s)return
   const n=layout(slots,synth,fit).sizes[idx]
   ctx??=new AudioContext();await ctx.resume()
   if(!d.open||slots[idx]!==s)return
   const buf=ctx.createBuffer(1,n,hz);buf.copyToChannel(hit(s,n),0)
   const src=ctx.createBufferSource();src.buffer=buf;src.playbackRate.value=synth?2**((i-7)/12):1
   src.connect(ctx.destination);playing=src;pads[i].classList.add('playing')
   src.onended=()=>{if(playing===src){playing=null;pads[i].classList.remove('playing')}}
   src.start()
  }
  mode.onchange=()=>{
   remember();synth=mode.selectedIndex===1
   if(synth&&idx&&slots[idx]){const s=slots[idx];slots=blank();slots[0]=s}
   idx=0;draw();say(synth?'key 8 · middle c · undo restores your kit':'drop samples on the keys to assign them')
  }
  function add(items,start=idx){
   valid(items.length&&items.every(s=>s.hi>0),'no audio')
   valid(items.length<=(synth?1:24),'choose up to '+(synth?1:24)+' samples')
   if(start+items.length>24)start=0
   remember();idx=start;slots.splice(start,items.length,...items);draw()
   say(items.length+' loaded · drag keys to swap · click waveform for in, shift + click for out')
  }
  async function load(files,start=idx){
   const list=files.filter(f=>!f.name.startsWith('.')&&/\.(wav|mp3|aiff?|aifc)$/i.test(f.name)).sort((a,b)=>a.name.localeCompare(b.name,'en',{numeric:true}))
   valid(list.length&&list.length<=(synth?1:24),'choose '+(synth?'one sample':'1–24 wav, mp3 or aiff files'))
   valid(list.reduce((a,f)=>a+f.size,0)<=64000000,'select under 64 mb')
   let count=0;const items=[]
   for(const f of list){
    say('reading '+f.name)
    const data=await f.arrayBuffer(),patch=metadata(new Uint8Array(data))
    const audio=await decode(data);if(!d.open)return
    count+=audio.length;valid(count<=hz*180,'select less than 3 minutes of audio')
    if(patch?.type==='drum'){
     valid(list.length===1,'open one kit at a time')
     const sounds=unpack(audio,patch)
     remember();slots=sounds;idx=Math.max(0,slots.findIndex(Boolean));name.value=(patch.name||'kit').toLowerCase().slice(0,24);synth=false;fit=false;draw()
     say('kit audio and slices imported · pitch, level, fx and play modes reset');return
    }
    items.push({audio,lo:0,hi:audio.length,name:f.name.toLowerCase()})
   }
   add(items,start)
  }
  picker.onchange=()=>{const files=[...picker.files];picker.value='';if(files.length)task(()=>load(files))}
  const black=[1,3,5,8,10];let white=0
  for(let i=0;i<24;i++){
   const sharp=black.includes(i%12)
   const b=button(keysPanel,String(i+1).padStart(2,'0'),()=>preview(i),sharp?'sharp':'natural')
   b.style.left=(white-(sharp?.315:0))*100/14+'%';if(!sharp)white++
   pads.push(b);b.draggable=true;b.dataset.slot=i
   b.ondragstart=e=>{drag=i;e.dataTransfer.setData('text/plain',String(i))}
   b.ondragend=()=>{drag=-1}
  }
  for(const type of ['dragenter','dragover','dragleave','drop'])d.addEventListener(type,e=>{
   e.preventDefault();e.stopPropagation()
   if(type!=='drop'||locked||recording)return
   const dest=synth?0:Number(e.target.dataset.slot??idx)
   if(drag>=0){
    if(!synth){remember();[slots[drag],slots[dest]]=[slots[dest],slots[drag]];idx=dest;draw()}
    drag=-1;return
   }
   const files=[...e.dataTransfer.files],dir=e.dataTransfer.items[0]?.webkitGetAsEntry?.()
   task(async()=>{
    if(!dir?.isDirectory)return load(files,dest)
    const reader=dir.createReader(),entries=[]
    while(true){const batch=await new Promise((ok,no)=>reader.readEntries(ok,no));if(!batch.length)break;entries.push(...batch.filter(x=>x.isFile))}
    return load(await Promise.all(entries.map(x=>new Promise((ok,no)=>x.file(ok,no)))),dest)
   })
  })
  d.onkeydown=e=>{
   if(e.metaKey||e.ctrlKey||e.altKey||e.target.closest('input,select'))return
   if(e.code==='Space'){e.preventDefault();stop();return}
   const i=keys.indexOf(e.key.toLowerCase())
   if(i>=0&&!e.repeat){e.preventDefault();preview(e.shiftKey?12+i:i)}
  }
  d.onclose=()=>{
   clearTimeout(timer);stop();ctx?.close()
   if(recording||locked)bridge({sampleStudio:'cancel'}).catch(()=>{})
   drafts.set(demoMode,{slots,idx,name:name.value,synth,fit});d.remove()
  }
  d.showModal();draw();close.focus()
  say('drop a kit, folder or loop · a w s e d r … · shift for octave 2 · space stops')
  if(source)task(async()=>{
   const data=await source.load()
   valid(d.open&&data.length,'no audio')
   let audio=data
   if(source.rate!==hz){
    const off=new OfflineAudioContext(1,Math.round(data.length*hz/source.rate),hz)
    const b=off.createBuffer(1,data.length,source.rate);b.copyToChannel(data,0)
    const src=off.createBufferSource();src.buffer=b;src.connect(off.destination);src.start()
    audio=(await off.startRendering()).getChannelData(0)
   }
   add([{audio,lo:0,hi:audio.length,name:source.name}])
   if(source.truncated)say('first 30 s loaded · trim or auto slice')
  })
 }
})()
