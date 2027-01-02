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
  if(fit==='stretch'&&raw>capacity){
   const scaled=sizes.map(n=>n?Math.max(2,Math.floor(n*capacity/raw)):0)
   let rest=capacity-scaled.reduce((a,b)=>a+b,0)
   scaled[scaled.indexOf(Math.max(...scaled))]+=rest
   return {sizes:scaled,raw,gap,capacity,used:capacity}
  }
  let max=Infinity
  if(fit&&raw>capacity){
   let lo=0,hi=capacity+1
   while(hi-lo>1){let mid=Math.floor((hi+lo)/2);if(total(mid)>capacity)hi=mid;else lo=mid}
   max=lo
  }
  return {sizes:sizes.map(n=>Math.min(n,max)),raw,gap,capacity,used:total(max)}
 }
 function hit(s,n,fit){
  if(fit==='stretch'&&n<s.hi-s.lo)return squeeze(s,n)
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
   pcm.set(hit(slots[i],n,fit),pos)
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
 // Keep attack positions in the original audio. Compare short-term energy and
 // high-frequency energy to separate quiet hats from sustained bass.
 function chops(s,smart,count,sensitivity){
  const {audio:a,lo,hi}=s
  valid(hi-lo>=count*2,'loop too short')
  const points=[lo]
  if(!smart){
   for(let i=1;i<count;i++)points.push(lo+Math.round(i*(hi-lo)/count))
  }else{
   const step=128,candidates=[]
   let level=0,bright=0,peak=0
   for(let k=lo;k<hi;k+=step){
    let power=0,high=0
    for(let j=k;j<Math.min(k+step,hi);j++){
     power+=a[j]*a[j]
     high+=(a[j]-(j>lo?a[j-1]:0))**2
    }
    const rms=Math.sqrt(power/step),hf=Math.sqrt(high/step)
    const threshold=2.35-sensitivity*.012
    const score=Math.max(0,rms-threshold*level)+.85*Math.max(0,hf-threshold*bright)
    if(score>0)candidates.push([k,score])
    peak=Math.max(peak,score)
    level=Math.max(rms,.89*level);bright=Math.max(hf,.86*bright)
   }
   const distance=Math.round(hz*(.125-.0009*sensitivity))
   for(const [k,score] of candidates.sort((a,b)=>b[1]-a[1])){
    if(points.length>=count||score<Math.max(.00001,peak*(.22-.0021*sensitivity)))break
    if(hi-k<step||points.some(p=>Math.abs(k-p)<distance))continue
    let at=k
    for(let j=k-1;j>=Math.max(lo,k-88);j--){
     if(Math.abs(a[j])<Math.abs(a[at]))at=j
     if(a[j]*a[j+1]<=0){at=j;break}
    }
    points.push(at)
   }
   points.sort((a,b)=>a-b)
  }
  return blank().map((_,i)=>i<points.length?{audio:a,lo:points[i],hi:points[i+1]??hi,name:'slice '+(i+1)}:null)
 }
 // Overlap-add with local waveform alignment. Anchor the first attack and
 // final tail, crossfading neighbouring grains without changing sample rate.
 function squeeze(s,n){
  const a=s.audio,len=s.hi-s.lo,out=new Float32Array(n)
  const hop=Math.min(768,Math.floor(n/4))
  if(hop<8)return a.slice(s.lo,s.lo+n)
  out.set(a.subarray(s.lo,s.lo+2*hop))
  for(let pos=hop;pos<n-hop;pos+=hop){
   const width=Math.min(hop*2,n-pos),last=pos+width===n
   const target=last?len-width:Math.round(pos*(len-2*hop)/(n-2*hop))
   let best=target,score=-Infinity
   if(!last)for(let k=Math.max(0,target-180);k<=Math.min(len-width,target+180);k+=2){
    let cross=0,norm=1e-12
    for(let j=0;j<hop;j+=8){
     const x=out[pos+j],y=a[s.lo+k+j]
     cross+=x*y;norm+=x*x+y*y
    }
    const value=cross/norm-.000025*Math.abs(k-target)
    if(value>score){score=value;best=k}
   }
   for(let j=0;j<width;j++){
    const t=Math.min(1,j/hop)
    out[pos+j]=out[pos+j]*(1-t)+a[s.lo+best+j]*t
   }
  }
  return out
 }
 function samplePreview(bytes){
  const v=new DataView(bytes.buffer,bytes.byteOffset,bytes.length)
  let start=0,n=0,little=false,mono=false,rate=0
  for(let pos=12;pos+8<=bytes.length;){
   const size=v.getUint32(pos+4),i=pos+8,end=i+size
   valid(end<=bytes.length,'incomplete audio')
   const tag=String.fromCharCode(...bytes.subarray(pos,pos+4))
   if(tag==='COMM'&&size>=18){
    mono=v.getUint16(i)===1&&v.getUint16(i+6)===16
    rate=Math.round(v.getUint32(i+10)*2**(v.getUint16(i+8)-16383-31))
    if(size>=22){
     const fmt=String.fromCharCode(...bytes.subarray(i+18,i+22))
     valid(fmt==='sowt'||fmt==='NONE','unsupported audio format')
     little=fmt==='sowt'
    }
   }
   if(tag==='SSND'&&size>=8){
    start=i+8+v.getUint32(i)
    n=Math.floor((end-start)/2)
   }
   pos=end+(size&1)
  }
  valid(mono&&n>0&&rate>=8000&&rate<=96000,'no playable mono sample')
  const pcm=new Float32Array(n)
  for(let j=0;j<n;j++)pcm[j]=v.getInt16(start+j*2,little)/32768
  const patch=metadata(bytes)
  const marks=patch?.type==='drum'&&Array.isArray(patch.start)?patch.start.slice(0,24).map(frame).filter((x,i)=>x>0&&x<n&&frame(patch.end?.[i])>x):[]
  return {pcm,rate,marks}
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
 // Read DIG export labels without changing paths or embedded audio.
 window.digInfo=filename=>{
  const stem=filename.normalize('NFC').replace(/\.wav$/i,'')
  const [track,...tokens]=stem.split(/\s*·\s*/)
  const split=track.indexOf(' - ')
  const artist=split<0?'':track.slice(0,split).split(' = ')[0].trim()
  let title=split<0?track:track.slice(split+3).trim()
  if(artist){
   const lower=title.toLowerCase(),a=artist.toLowerCase()
   if(lower.endsWith(' - '+a))title=title.slice(0,-a.length-3)
   else if(lower.startsWith(a+'- '))title=title.slice(a.length+2)
  }
  const meta={name:title||track||stem,artist:artist||'—',bpm:'—',bars:'—',key:'—',pad:''}
  for(const part of tokens){
   let m
   if((m=part.match(/^pad\s+(\d+)$/i)))meta.pad='pad '+m[1]
   else if((m=part.match(/^(\d+(?:\.\d+)?)\s*bpm$/i)))meta.bpm=m[1]
   else if((m=part.match(/^(\d+(?:\.\d+)?)[ -](bars?|beats?)\b/i)))meta.bars=m[1]+(/^beat/i.test(m[2])?' '+m[2]:'')
   else if((m=part.match(/^([A-G][#♯b♭]?(?:m|maj|min)?)(?:\s*\(([^)]+)\))?$/i))){
    meta.key=m[1]
    if(m[2])meta.name+=' ('+m[2]+')'
   }
  }
  return meta
 }
 window.digLabel=m=>m.name
 // DIG rounds BPM. Validate the 4/4 interpretation, then use exact PCM endpoints.
 window.digGrid=s=>{
  if(!s?.name)return null
  const {bars,bpm}=window.digInfo(s.name)
  const beats=parseFloat(bars)*(/beat/i.test(bars)?1:4)
  if(!Number.isInteger(beats)||beats<1||beats>384||!(+bpm>0))return null
  const seconds=(s.hi-s.lo)/hz,expected=beats*60/+bpm
  if(Math.abs(seconds-expected)>expected*.02)return null
  let count=beats
  while(count>24&&count%2===0)count/=2
  if(count>24)return null
  return {count:Math.max(4,count),label:bpm+' bpm · '+bars+(/beat/i.test(bars)?'':bars==='1'?' bar':' bars')}
 }
 function cleanDigName(name){
  return /·\s*pad\s+\d+/i.test(name)?window.digInfo(name).name:name
 }
 window.decodeChop=decode
 window.previewPreset=samplePreview
 window.demoPreset=(drum,i)=>{
  const slots=demo()
  slots.unshift(...slots.splice(0,i))
  if(!drum)slots[0]=slots.find(Boolean)
  return samplePreview(build(slots,!drum,false,'demo').bytes)
 }
 const drafts=new Map()
 window.saveDigs=async files=>{
  if(mock||!wavDrop(files))throw Error('drop wav files into digs')
  const names=[]
  for(const f of files){
   if(f.size>64000000)throw Error('choose a wav up to 64 mb')
   const data=new Uint8Array(await f.arrayBuffer())
   let raw=''
   for(let i=0;i<data.length;i+=16384)raw+=String.fromCharCode(...data.subarray(i,i+16384))
   names.push(await bridge({diskMedia:'saveDig',cloud:true,name:f.name,bytes:btoa(raw)}))
  }
  return names
 }
 window.convertDig=async(raw,filename,synth,name)=>{
  const audio=await decode(Uint8Array.from(atob(raw),c=>c.charCodeAt(0)).buffer)
  const loop={audio,lo:0,hi:audio.length,name:filename}
  const grid=window.digGrid(loop)
  const slots=synth?blank():chops(loop,!grid,grid?.count||24,60)
  if(synth)slots[0]=loop
  return build(slots,synth,'stretch',name)
 }
 window.saveSampleFile=async(file,synth,folder,refresh=true)=>{
  if(mock)throw Error('leave demo to save')
  let str=''
  for(let i=0;i<file.bytes.length;i+=16384)str+=String.fromCharCode(...file.bytes.subarray(i,i+16384))
  const path=await bridge({cloudAudio:'saveKit',synth,folder,name:file.name.slice(0,-4),bytes:btoa(str)})
  if(refresh)await window.afterSampleSave?.(path)
  return path
 }
 window.openSamples=function(source,kind=source?'clip':'drum',withDig=false){
  if($('sampleStudio'))return
  const d=document.createElement('dialog');d.id='sampleStudio';document.body.append(d)
  const el=(parent,type,text='',cls='')=>{const e=document.createElement(type);e.textContent=text;e.className=cls;parent.append(e);return e}
  const button=(p,t,fn,c)=>{const b=el(p,'button',t,c);b.onclick=fn;return b}
  const line=()=>el(d,'div','','ssLine')
  d.addEventListener('click',e=>{
   if((locked||recording)&&e.target!==close&&!(recording&&e.target===mic)){e.preventDefault();e.stopImmediatePropagation()}
  },true)
  const melodic=kind==='sampler',demoMode=(withDig?'dig:':'')+kind+':'+mock
  const wav=source?.files||null
  const draft=source?.local?{slots:blank(),name:cleanDigName(source.name).toLowerCase().replace(/[^a-z0-9 _-]+/g,' ').trim().slice(0,24)||'dig',chopping:!melodic,synth:melodic,idx:0,fit:false}:wav?{slots:blank(),name:cleanDigName(wav[0].name.slice(0,-4)).toLowerCase().replace(/[^a-z0-9 _-]+/g,' ').slice(0,24).trim()||'new kit',chopping:!melodic&&wav.length===1,synth:melodic,idx:0,fit:false}:drafts.get(demoMode)||{slots:mock&&!source&&!withDig?demo():blank(),name:(mock?'demo ':'new ')+(melodic?'sample':'kit'),synth:melodic,chopping:withDig&&!melodic,fit:false,idx:0}
  let {slots,synth,fit,idx}=draft,history=[],ctx,playing,drag=-1,recording=false,timer,locked=false
  const head=line(),title=el(head,'h2',melodic?'sampler':source?'sample':'drum kit')
  const mode=el(head,'select')
  mode.setAttribute('aria-label','keyboard mode')
  for(const t of ['kit','chop','sampler'])el(mode,'option',t)
  mode.hidden=melodic&&!withDig
  if(kind==='drum'&&!withDig)mode.options[2].remove()
  let chopping=!!draft.chopping,original=draft.original
  mode.selectedIndex=synth?2:+chopping
  const name=el(head,'input');name.value=draft.name;name.maxLength=24;name.setAttribute('aria-label','preset name')
  let digActive=false,workspace,slot,observer,lastFrame
  let dropKey=null,dropToDigs=false
  function digsRect(){
   const b=$('digsSource')
   if(!b||!$('presetBody')?.classList.contains('digEditing'))return []
   const r=b.getBoundingClientRect(),panel=$('sampleFolders').getBoundingClientRect()
   const top=Math.max(panel.top,r.top)
   return [r.x,top,r.width,Math.max(0,Math.min(panel.bottom,r.bottom)-top)]
  }
  function editorRect(){
   const {x,y,width,height}=d.getBoundingClientRect()
   return [x,y,width,height]
  }
  let hintTimer
  function nativeDrop({mode,x,y,bytes,name}){
   if(!d.open||!digActive)return
   const hit=document.elementFromPoint(x,y),target=hit?.closest('[data-slot]')
   const overDigs=!!hit?.closest('#digsSource')
   $('digsSource')?.classList.toggle('soundTarget',mode==='hover'&&overDigs)
   for(const pad of pads)pad.classList.toggle('ssDrop',mode==='hover'&&!overDigs&&!locked&&!recording&&(synth||chopping||pad===target))
   if(locked||recording)return
   if(['gesture','entered','begin','file','error'].includes(mode))clearTimeout(hintTimer)
   if(mode==='gesture'||mode==='entered'){
    if(mode==='gesture')say('hold WAV until the keyboard lights up')
    hintTimer=setTimeout(()=>{if(d.open&&digActive&&!locked&&!recording)say('no drop received? open dig chops to pick the exported wav')},6000)
   }
   if(mode==='entered')say('wav detected · drop on the keyboard')
   if(mode==='other'&&drag<0)say('drop detected · waiting for audio')
   if(mode==='begin'){
    dropToDigs=overDigs
    dropKey=target?Number(target.dataset.slot):null
    say('receiving wav…')
   }
   if(mode==='error')say('could not read this drop · drag one WAV from DIG')
   if(mode==='file'&&dropToDigs&&!mock)return task(async()=>{
    await bridge({diskMedia:'saveDig',cloud:true,name,bytes})
    say('saved in digs');window.refreshCloudAudio?.()
   })
   if(mode==='file')return task(()=>importDig(bytes,dropKey,name))
  }
  async function importDig(bytes,key,name='dig.wav'){
    const raw=atob(bytes),data=new Uint8Array(raw.length)
    for(let i=0;i<raw.length;i++)data[i]=raw.charCodeAt(i)
    const audio=await decode(data.buffer)
    let result=''
    if(!mock){
     try{
      await bridge({diskMedia:'saveDig',cloud:true,name,bytes})
      result='saved in digs'
      window.refreshCloudAudio?.()
     }catch(e){result='could not save in digs · '+e.message}
    }
    if(d.open){add([{audio,lo:0,hi:audio.length,name}],key);if(result)say(result)}
  }
  function frame(){
   const {x,y,width,height}=slot.getBoundingClientRect()
   return [x,y,width,height].map(n=>Math.max(0,Math.round(n)))
  }
  function align(event){
   if(!digActive||!slot)return
   const next=frame()
   if(event?.type!=='scroll'&&next.every((v,i)=>v===lastFrame[i]))return
   lastFrame=next
   bridge({dig:'layout',frame:next,editor:editorRect(),digs:digsRect()}).catch(()=>{})
  }
  function dock(){
   if(workspace)return
   const body=$('presetBody')
   const inline=body&&!$('presets').hidden&&!$('sampleFolders').hidden
   if(d.open)d.close()
   workspace=el(inline?body:document.body,'div','','digWorkspace')
   slot=el(workspace,'div','','digSlot')
   workspace.append(d)
   if(inline){
    body.classList.add('digEditing')
    $('openDig').setAttribute('aria-pressed','true')
    window.closeDigWorkspace=()=>d.close()
    d.show()
   }else{
    workspace.classList.add('digOverlay')
    d.showModal()
   }
   d.classList.add('withDig')
   observer=new ResizeObserver(align)
   observer.observe(slot)
   observer.observe(document.body)
   if(inline)observer.observe(body)
   $('sampleFolders')?.addEventListener('scroll',align)
   window.addEventListener('resize',align)
   close.focus()
  }
  function undock(){
   observer?.disconnect()
   $('sampleFolders')?.removeEventListener('scroll',align)
   window.removeEventListener('resize',align)
   if(!workspace)return
   $('presetBody')?.classList.remove('digEditing')
   $('openDig')?.setAttribute('aria-pressed','false')
   delete window.closeDigWorkspace
   workspace.remove()
   workspace=slot=null
  }
  const dig=button(head,'dig.au',async()=>{
   if(digActive){
    chopPicker.hidden=true;clearTimeout(hintTimer);digActive=false;workspace.classList.add('digHidden');dig.textContent='dig.au'
    await bridge({dig:'close'}).catch(()=>{})
    say('dig closed')
    return
   }
   digActive=true;dig.disabled=true;dig.textContent='loading…'
   say('opening dig audio unit…')
   try{
    dock();workspace.classList.remove('digHidden')
    lastFrame=frame()
    window.sampleDrop=nativeDrop
    await bridge({dig:'open',frame:lastFrame,editor:editorRect(),digs:digsRect()})
    if(!d.open)return
    chopPicker.hidden=false
    dig.textContent='keyboard only'
    say(chopping?'drop a wav loop from dig · smart chop maps attacks to keys':synth?'drag wav from dig to the keyboard · key 8 is middle c':'drag wav from dig to a key · choose chop to slice a loop')
   }catch(e){
    if(d.open)bridge({dig:'close'}).catch(()=>{})
    digActive=false;workspace?.classList.add('digHidden');dig.textContent='dig.au';say(e.message||String(e))
   }finally{dig.disabled=false}
  })
  dig.hidden=!!$('openDig')?.hidden
  const close=button(head,'close',()=>d.close(),'ssPush')
  const bar=line(),picker=el(d,'input');picker.type='file';picker.multiple=true;picker.accept='.aif,.aiff,.aifc,.wav,.mp3';picker.hidden=true
  button(bar,'+ import',()=>picker.click())
  const chopPicker=button(bar,'dig chops…',()=>task(async()=>{
   const item=await bridge({dig:'chops'})
   if(item&&d.open&&digActive)await importDig(item.bytes,null,item.name)
  }))
  chopPicker.hidden=true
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
  const controls=line()
  const method=el(controls,'select')
  for(const t of ['smart chop','equal slices','transients'])el(method,'option',t)
  const limitLabel=el(controls,'label'),number=el(controls,'select')
  for(let i=2;i<=24;i++)el(number,'option',String(i))
  number.value=draft.count||'24'
  const sensLabel=el(controls,'label'),sens=el(controls,'input')
  sens.type='range';sens.min=0;sens.max=100;sens.value=draft.sens||'60'
  method.selectedIndex=draft.method||0
  const split=button(controls,'re-slice',()=>task(()=>divide(original)))
  const hits=el(controls,'span','','ssPush')
  function sliceLoop(loop,fresh=false){
   const grid=method.selectedIndex===0&&window.digGrid(loop)
   const count=grid?grid.count:+number.value
   const next=chops(loop,!grid&&method.selectedIndex!==1,count,+sens.value)
   if(fresh&&grid&&loop.hi-loop.lo>limit-128)fit='stretch'
   return next
  }
  function divide(source,fresh=false){
   valid(source,'drop a loop first')
   remember()
   slots=sliceLoop(source,fresh);original=source;idx=0;draw()
   say(slots[1]?'slices mapped · undo restores previous edits':'no distinct attacks · increase sensitivity or use equal slices')
  }
  sens.oninput=()=>sensLabel.textContent='sensitivity '+sens.value
  for(const e of [sens,method,number])e.onchange=()=>{if(original)task(()=>divide(original));else draw()}
  const undo=button(bar,'undo',()=>{const prev=history.pop();if(prev){({slots,idx,synth,fit,chopping,original}=prev);name.value=prev.name;draw()}})
  button(bar,'clear',()=>{remember();slots=blank();original=null;idx=0;fit=false;draw();say('cleared · undo to restore')})
  const meter=el(bar,'span','','ssPush')
  const label=el(bar,'label'),check=el(label,'input');check.type='checkbox';label.append(' auto fit');label.title='shorten audio to fit, preserving pitch • audition before sending'
  check.onchange=()=>{fit=check.checked?'stretch':false;draw()}
  const lineMeter=el(d,'div','','ssMeter'),fill=el(lineMeter,'div')
  const keysPanel=el(d,'div','','ssKeyboard'),pads=[]
  const detail=line(),sampleName=el(detail,'strong')
  const play=button(detail,'▷ play',()=>preview(idx))
  button(detail,'stop',()=>stop())
  const trim=['in','out'].map(t=>{const l=el(detail,'label',t+' · ms '),e=el(l,'input');e.type='number';e.min=0;e.step=.1;return e})
  const remove=button(detail,'remove',()=>{remember();slots[idx]=null;draw()})
  const canvas=el(d,'canvas');canvas.height=480;canvas.width=960
  const destination=line(),folderLabel=el(destination,'label','save in '),folder=el(folderLabel,'input')
  folder.setAttribute('aria-label','preset folder');folder.maxLength=24;folder.value=source?.folder||'qennel'
  const options=el(destination,'datalist');options.id='soundDestinations';folder.setAttribute('list',options.id)
  folder.placeholder='choose or type a folder'
  destination.hidden=mock
  if(!mock){
   folder.onfocus=()=>{options.replaceChildren();for(const title of window.sampleFoldersFor?.(synth)||[])el(options,'option',title).value=title;folder.select()}
   el(destination,'span',source?.fromDigs?'save a copy · original stays in digs':'choose a folder or type a new name','ssStatus')
  }
  const foot=line(),status=el(foot,'span','','ssStatus')
  function say(t){status.textContent=t}
  function save(queue){task(async()=>{
   const file=build(slots,synth,fit,name.value.trim().toLowerCase())
   if(queue){
    if(mock){queueAif([file]);d.close();return}
    const path=await window.saveSampleFile(file,synth,folder.value.trim().toLowerCase())
    say('saved · '+path)
    return
   }
   let str=''
   for(let i=0;i<file.bytes.length;i+=16384)str+=String.fromCharCode(...file.bytes.subarray(i,i+16384))
   if(await bridge({sampleStudio:'export',bytes:btoa(str),name:file.name.slice(0,-4)}))say(file.name+' · saved and verified')
  })}
  const saveBtn=button(foot,'export .aif ↗',()=>save(false),'ssPush')
  const queue=button(foot,mock?'add to queue':'save to folder',()=>save(true),'black')
  function remember(){
   history.push({slots:slots.slice(),idx,synth,fit,chopping,original,name:name.value})
   if(history.length>6)history.shift()
  }
  function stop(){playing?.stop();playing=null;pads.forEach(p=>p.classList.remove('playing'))}
  function draw(){
   const plan=layout(slots,synth,fit),s=slots[idx]
   if(wav||withDig)title.textContent=synth?'sampler':'drum kit'
   mode.selectedIndex=synth?2:+chopping;check.checked=!!fit
   controls.style.display=chopping?'flex':'none'
   const grid=chopping&&method.selectedIndex===0&&window.digGrid(original)
   const manual=!grid&&method.selectedIndex!==1
   sens.disabled=sensLabel.hidden=!manual
   sens.style.display=manual?'':'none'
   limitLabel.hidden=number.hidden=!!grid
   sens.oninput();limitLabel.textContent=manual?'max slices':'slices'
   hits.textContent=(grid?grid.label+' · ':'')+slots.filter(Boolean).length+' / 24 keys'
   split.disabled=!original
   picker.multiple=!chopping&&!synth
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
   remove.disabled=play.disabled=!s
   trim.forEach((e,i)=>{e.disabled=!s;e.value=s?((i?s.hi:s.lo)*1000/hz).toFixed(2):''})
   const n=plan.sizes[idx]
   sampleName.textContent=(synth?'sampler':'key '+(idx+1))+' / '+(s?cleanDigName(s.name).normalize('NFC')+(n<s.hi-s.lo?' · fitted '+Math.round(n*1000/hz)+' ms':''):'empty')
   if(fit&&excess)sampleName.textContent+=" · pitch preserved"
   const g=canvas.getContext('2d'),w=canvas.width,h=canvas.height
   g.clearRect(0,0,w,h)
   if(!s)return
   const a=s.audio,scale=w/a.length
   const shown=fit==='stretch'?s.hi-s.lo:n
   g.fillStyle=getComputedStyle(d).getPropertyValue('--blue').trim()||'#2762dc'
   g.globalAlpha=.12;g.fillRect(s.lo*scale,0,shown*scale,h);g.globalAlpha=1
   for(let x=0;x<w;x+=2){
    let peak=0
    for(let i=Math.floor(x/scale);i<Math.min(a.length,(x+2)/scale);i++)peak=Math.max(peak,Math.abs(a[i]))
    g.globalAlpha=x>=s.lo*scale&&x<(s.lo+shown)*scale?1:.28
    g.fillRect(x,h*(1-peak)/2,2,Math.max(2,h*peak))
   }
   g.globalAlpha=1
   if(chopping){
    g.save();g.fillStyle=getComputedStyle(d).color
    for(const part of slots)if(part&&part.audio===a)g.fillRect(part.lo*scale,0,2,h)
    g.restore()
   }
   for(const v of [s.lo,s.lo+shown])g.fillRect(Math.min(w-4,v*scale),0,4,h)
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
   const buf=ctx.createBuffer(1,n,hz);buf.copyToChannel(hit(s,n,fit),0)
   const src=ctx.createBufferSource();src.buffer=buf;src.playbackRate.value=synth?2**((i-7)/12):1
   src.connect(ctx.destination);playing=src;pads[i].classList.add('playing')
   src.onended=()=>{if(playing===src){playing=null;pads[i].classList.remove('playing')}}
   src.start()
  }
  mode.onchange=()=>{
   if(locked||recording){draw();return}
   stop()
   const choice=mode.selectedIndex,selected=(wav||withDig)&&chopping&&choice===2&&original?original:slots[idx]
   remember();synth=choice===2;chopping=choice===1
   if(chopping){
    original=selected||slots.find(Boolean)
    if(original&&original.hi-original.lo>=48)slots=sliceLoop(original,true)
    else{slots=blank();original=null}
   }else if(synth){slots=blank();slots[0]=selected}
   idx=0;draw()
   say(chopping?'drop one loop from DIG · undo restores the previous kit':synth?'key 8 · middle c':'drop WAVs to fill free keys · drop on a key to replace')
  }
  function add(items,start=null){
   valid(items.length&&items.every(s=>s.hi>0),'no audio')
   valid(items.length<=(synth?1:24),'choose up to '+(synth?1:24)+' samples')
   if(chopping){valid(items.length===1,'drop one loop for chop');return divide(items[0],true)}
   const targets=synth?[0]:slots.map((_,i)=>i).filter(i=>!slots[i])
   if(!synth&&start!=null&&items.length===1)targets.splice(0,targets.length,start)
   valid(targets.length>=items.length,'not enough free keys · clear or drop one sample on a key')
   remember();idx=targets[0];items.forEach((s,i)=>slots[targets[i]]=s);draw()
   say(items.length+' loaded · drag keys to swap · click waveform for in, shift + click for out')
  }
  async function load(files,start=null){
   const list=files.filter(f=>!f.name.startsWith('.')&&/\.(wav|mp3|aiff?|aifc)$/i.test(f.name)).sort((a,b)=>a.name.localeCompare(b.name,'en',{numeric:true}))
   valid(list.length&&list.length<=(synth?1:24),'choose '+(synth?'one sample':'1–24 wav, mp3 or aiff files'))
   valid(list.reduce((a,f)=>a+f.size,0)<=64000000,'select under 64 mb')
   let count=0;const items=[]
   for(const f of list){
    say('reading '+cleanDigName(f.name).normalize('NFC'))
    const data=await f.arrayBuffer(),patch=metadata(new Uint8Array(data))
    const audio=await decode(data);if(!d.open)return
    count+=audio.length;valid(count<=hz*180,'select less than 3 minutes of audio')
    if(!synth&&!chopping&&patch?.type==='drum'){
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
   if(type==='dragover'&&drag<0)e.dataTransfer.dropEffect='copy'
   const hover=type==='dragover'&&!locked&&!recording?e.target.closest('[data-slot]'):null
   for(const p of pads)p.classList.toggle('ssDrop',!!hover&&(synth||chopping||p===hover))
   if(type!=='drop'||locked||recording)return
   const target=e.target.closest('[data-slot]')
   const dest=synth?0:target?Number(target.dataset.slot):null
   if(drag>=0){
    if(!synth&&dest!=null){remember();[slots[drag],slots[dest]]=[slots[dest],slots[drag]];idx=dest;draw()}
    drag=-1;return
   }
   const files=[...e.dataTransfer.files],dir=e.dataTransfer.items[0]?.webkitGetAsEntry?.()
   if(!files.length&&!dir?.isDirectory){say('drag the WAV file from dig, or export it and use import');return}
   return task(async()=>{
    if(!dir?.isDirectory)return load(files,dest)
    const reader=dir.createReader(),entries=[]
    while(true){const batch=await new Promise((ok,no)=>reader.readEntries(ok,no));if(!batch.length)break;entries.push(...batch.filter(x=>x.isFile))}
    return load(await Promise.all(entries.map(x=>new Promise((ok,no)=>x.file(ok,no)))),dest)
   })
  })
  d.onkeydown=e=>{
   if(e.key==='Escape'&&workspace){e.preventDefault();d.close();return}
   if(e.metaKey||e.ctrlKey||e.altKey||e.target.closest('input,select'))return
   if(e.code==='Space'){e.preventDefault();stop();return}
   const i=keys.indexOf(e.key.toLowerCase())
   if(i>=0&&!e.repeat){e.preventDefault();preview(e.shiftKey?12+i:i)}
  }
  d.onclose=()=>{
   if(d.open)return // switching from a modal to the inline editor
   clearTimeout(hintTimer)
   if(window.sampleDrop===nativeDrop)delete window.sampleDrop
   undock()
   if(window.diskActive?.()==='library')window.reloadMirroredLibrary?.()
   if(digActive)bridge({dig:'close'}).catch(()=>{})
   clearTimeout(timer);stop();ctx?.close()
   if(recording||locked)bridge({sampleStudio:'cancel'}).catch(()=>{})
   if(!wav&&!source?.local)drafts.set(demoMode,{slots,idx,name:name.value,synth,fit,chopping,original,count:number.value,sens:sens.value,method:method.selectedIndex});d.remove()
  }
  if(!withDig){d.showModal();close.focus()}
  draw()
  say(synth?'drop one sound · key 8 is middle c · 6 s maximum':'drop WAV from DIG · kit fills free keys · chop splits one loop')
  if(withDig){
   const initialMode=melodic?2:1
   if(mode.selectedIndex!==initialMode){mode.selectedIndex=initialMode;mode.onchange()}
   dig.onclick()
  }
  if(wav)return task(()=>load(wav))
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
   if(source.truncated)say('first 30 s loaded · trim or chop')
  })
 }
})()
