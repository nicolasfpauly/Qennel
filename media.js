;(()=>{
 const groups=['clips','loops','recordings','files'],rate=44100
 let page='',data={},demo=null,epoch=0,working=false,ctx,token=0,sources=[],playing=false,offset=0,origin=0,limit=0
 let zoom=1,pan=0
 let group='',chosen=null,clip=-1,muted=new Set(),solo=-1,filter='',peakCache=new Map(),waveID=0
 const sec=f=>f.frames/f.rate,tracks=()=>data.rows.filter(r=>r.group==='tape')
 const clock=s=>Math.floor(s/60)+':'+String(Math.floor(s%60)).padStart(2,'0')
 let deckNow='tape',saved={tape:0,library:0}
 const tapeLength=()=>Math.max(...tracks().map(sec))
 const duration=()=>deckNow==='tape'?tapeLength():chosen?sec(chosen):0
 function el(p,t,text='',c=''){let e=document.createElement(t);if(c)e.className=c;e.textContent=displayLabel(text);p.append(e);return e}
 function button(p,text,fn,c=''){let b=el(p,'button',text,c);b.onclick=fn;return b}
 function note(s){
  const box=$('dmNotice')
  if(!box)return
  box.textContent=s
  box.getAnimations?.().forEach(a=>{a.currentTime=0;a.play()})
 }
 const call=(diskMedia,more={})=>mock?Promise.reject(Error('demo only')):bridge({diskMedia,cloud:page==='library',...more})
 function simulation(){
  const rows=[],clips=[]
  function add(group,name,n){rows.push({group,name,id:'d'+rows.length,rate,frames:n*rate,bytes:n*rate*2*(group==='loops'?4:1),path:group+'/'+name})}
  for(let i=0;i<4;i++)add('tape','track_'+(i+1)+'.aif',60)
  ;[[0,8,9,16,16,24,28,44,44,58],[0,12,14,21,24,36,38,58],[4,15,16,36,40,48,49,56],[0,4,6,10,12,20,26,33,36,52,53,58]].forEach((a,t)=>{for(let j=0;j<a.length;j+=2)clips.push([clips.length+1,t,a[j]*rate,a[j+1]*rate])})
  ;[['barbican','metal tap','sub pulse','white noise','glass'],['studio 01','late shift','loop 03'],['take 001','take 002','take 003'],['room tone','metro']].forEach((a,k)=>a.forEach((n,i)=>add(groups[k],n+(k===1?'.loop':'.wav'),[4,8,12,6,2][i]+2*k)))
  add('files','kick.wav',2);rows.at(-1).path='files/drums/kick.wav'
  add('files','thames.wav',10);rows.at(-1).path='files/field/london/thames.wav'
  return {rows,clips,indexed:true,markers:[1,4*rate,16*rate],folders:[...groups,'files/drums','files/field','files/field/london']}
 }
 function signal(f,at,count){
  if(f.pcm)return f.pcm.subarray(at,at+count)
  if(f.source)return signal(f.source,f.start+at,count)
  const a=new Float32Array(count),k=Number(f.id.slice(1)),ch=k%4
  const cuts=f.group==='tape'?(f.demoClips||data.clips||demo.clips).filter(c=>c[1]===ch):null
  let seed=at+k+1
  for(let i=0;i<count;i++){
   const j=i+at,t=j/rate,p=t%[.5,.25,.75,1][ch]
   if(cuts&&!cuts.some(c=>j>=c[2]&&j<c[3]))continue
   seed=(Math.imul(seed,1664525)+1013904223)>>>0
   a[i]=.47*Math.exp(-p*(8+ch*7))*(ch===1?seed/2147483648-1:Math.sin((380+ch*613+k*11)*p+12*(1-Math.exp(-48*p))))
  }
  return a
 }
 async function samples(f,start,count){
  if(mock)return signal(f,start,count)
  const raw=atob(await call('pcm',{id:f.source?.id||f.id,start:start+(f.start||0),count})),a=new Float32Array(raw.length/2)
  for(let i=0;i<a.length;i++)a[i]=((raw.charCodeAt(2*i)|(raw.charCodeAt(2*i+1)<<8))<<16>>16)/32768
  return a
 }
 // Match Clip Editor's TE_PK positive peaks, 4096 minimum scale and
 // five-column holds. Keep the horizontal density constant across windows.
 function binsFor(f){
  let bins=peakCache.get(f.id)
  if(!bins){bins=new Float32Array(Math.ceil(f.frames/256));bins.fill(-1);peakCache.set(f.id,bins)}
  return bins
 }
 function remember(f,start,a){
  if(f.source)return remember(f.source,f.start+start,a)
  const bins=binsFor(f)
  for(let j=0;j<a.length;){
   const i=Math.floor((start+j)/256),end=Math.min(a.length,(i+1)*256-start)
   let peak=Math.max(0,bins[i])
   while(j<end)peak=Math.max(peak,a[j++])
   bins[i]=peak
  }
 }
 function contour(bins,start,end,cols){
  const step=end-start>cols*128?5:1,levels=[]
  let peak=.125
  for(let x=0;x<cols;x+=step){
   const lo=Math.floor((start+(end-start)*x/cols)/256)
   const hi=Math.ceil((start+(end-start)*Math.min(cols,x+step)/cols)/256)
   let v=-1
   for(let i=lo;i<hi&&i<bins.length;i++)v=Math.max(v,bins[i])
   levels.push(v);peak=Math.max(peak,v)
  }
  const edge=[]
  for(let j=0;j<levels.length;j++){
   const v=levels[j],prev=j&&levels[j-1]>=0?levels[j-1]:v
   if(step===1){edge.push(v<0?null:v/peak);continue}
   for(const weight of [0,12,244,256,256]){
    if(edge.length===cols)break
    edge.push(v<0?null:(prev+(v-prev)*weight/256)/peak)
   }
  }
  return edge
 }
 const darkAudio=matchMedia('(prefers-color-scheme:dark)')
 const audioInk=(dark,active)=>dark?(active?'#4d9eff':'#699bce'):(active?'#1458cf':'#396aa9')
 const compactClip=height=>height<44
 function wave(canvas,f,start,end){
  canvas._wave=[f,start,end]
  if(f.group==='tape'){
   const clip=canvas.parentElement
   const compact=compactClip(clip.getBoundingClientRect?.().height??canvas.clientHeight)
   clip.classList.toggle('compact',compact)
   if(compact)return
  }
  const w=canvas.clientWidth,h=canvas.clientHeight
  if(!w||!h)return
  const scale=window.devicePixelRatio||1
  canvas.width=Math.round(w*scale);canvas.height=Math.round(h*scale)
  const g=canvas.getContext('2d'),active=f.group!=='tape'||canvas.parentElement.classList.contains('on')
  g.scale(scale,scale)
  const marks=active&&w>40,pad=marks?7:Math.min(2,w/4),base=h-8,span=Math.max(1,base-9)
  const cols=Math.max(2,Math.round(w-2*pad)),x=i=>pad+i*(w-2*pad)/(cols-1),y=v=>base-v*span
  const dark=darkAudio.matches,dim=dark?'#365477':'#9baaba'
  g.fillStyle=dim;g.fillRect(pad,base,w-2*pad,1)
  const source=f.source||f
  if(mock&&!peakCache.has(source.id)){
   for(let j=0;j<source.frames;j+=65536)remember(source,j,signal(source,j,Math.min(65536,source.frames-j)))
  }
  const bins=peakCache.get((f.source||f).id),at=f.source?f.start:0
  if(!bins)return
  const edge=contour(bins,start+at,end+at,cols)
  g.lineJoin='round';g.lineCap='round';g.lineWidth=active?2:1.7
  g.strokeStyle=audioInk(dark,active)
  g.beginPath()
  for(let i=0;i<cols;i++){
   if(edge[i]==null)continue
   if(!i||edge[i-1]==null)g.moveTo(x(i),y(edge[i]))
   else g.lineTo(x(i),y(edge[i]))
  }
  g.stroke()
  if(marks)for(const i of [0,cols-1]){
   g.fillStyle=dim
   for(let j=3;j<base;j+=5)g.fillRect(x(i),j,1,3)
   if(edge[i]==null)continue
   g.beginPath();g.arc(x(i),y(edge[i]),4,0,Math.PI*2)
   g.fillStyle=dark?'#010101':'#f2f3f4';g.fill();g.strokeStyle=i?(dark?'#fff':'#252627'):audioInk(dark,true);g.stroke()
  }
 }
 window.paintPresetWave=(canvas,pcm,marks)=>{
  const f={id:'preset-preview',frames:pcm.length}
  peakCache.delete(f.id);remember(f,0,pcm)
  wave(canvas,f,0,f.frames)
  peakCache.delete(f.id)
  const g=canvas.getContext('2d')
  g.fillStyle=darkAudio.matches?'#ffffff80':'#20212470'
  for(const m of marks)g.fillRect(7+(canvas.clientWidth-14)*m/f.frames,4,1,canvas.clientHeight-8)
 }
 // Prime the start of the selected sound without delaying the file list.
 async function prime(f){
  const id=++waveID
  if(mock||f.source||peakCache.has(f.id))return
  try{
   const a=await samples(f,0,Math.min(f.frames,Math.round(2*f.rate)))
   if(id===waveID && f===chosen && page){remember(f,0,a);redraw()}
  }catch(e){if(id===waveID&&f===chosen)note(e.message)}
 }
 function redraw(){if(page)for(const c of $(page).querySelectorAll('canvas'))if(c._wave)wave(c,...c._wave)}
 window.addEventListener('resize',()=>{if(page)$(page)._layout?.()})
 darkAudio.addEventListener('change',redraw)
 // Revisit the clip list only at a boundary or after a transport/mix change.
 function tapeLights(cuts){
  let last=-1,next=0
  return (frame,force=false)=>{
   if(!force&&frame>=last&&frame<next)return
   last=frame;next=Infinity
   for(const cut of cuts){
    const {start,end,lane,button}=cut
    if(frame<start)next=Math.min(next,start)
    else if(frame<end)next=Math.min(next,end)
    const lit=frame>=start&&frame<end&&audible(lane)
    if(lit!==cut.lit){button.classList.toggle('sounding',lit);cut.lit=lit}
   }
  }
 }
 const audible=i=>deckNow!=='tape'||(solo<0?!muted.has(i):i===solo)
 function highlight(force=false){
  if(page)$(page)._lights?.(playing&&deckNow==='tape'?Math.floor(offset*rate):-1,force)
 }
 function position(){
  if(playing)offset=Math.min(limit,Math.max(offset,ctx.currentTime-origin))
  if(!page||!data.rows)return
  saved[deckNow]=offset
  highlight()
  for(const deck of ['tape','library']){
   const end=deck==='tape'?tapeLength():chosen?sec(chosen):0
   const time=$(deck+'Clock')
   if(time)time.textContent=clock(saved[deck])+' / '+clock(end)
   for(const h of $(page).querySelectorAll((deck==='tape'?'.dmLane':'.dmWave')+' .dmHead'))h.style.left=(end?100*(deck==='tape'?(saved[deck]/end-pan)*zoom:saved[deck]/end):0)+'%'
  }
 }
 function stop(){
  token++;playing=false;highlight(true)
  for(const s of sources)s.node.stop()
  sources=[];if($(deckNow+'Play'))$(deckNow+'Play').textContent='▷  play'
  if(page)for(const b of $(page).querySelectorAll('.dmEntry .dmFlat'))b.textContent='▷'
 }
 function mix(){
  highlight(true)
  for(const s of sources)s.gain.gain.value=audible(s.i)?(deckNow==='tape'&&solo<0?.46:.86):0
  if(page)$(page).querySelectorAll('.dmLane').forEach((l,i)=>l.classList.toggle('dim',!audible(i)))
 }
 async function play(){
  if(playing){position();stop();return}
  if(working||!page||!data.rows||!duration())return
  stop();const t=token,files=deckNow==='tape'?tracks():[chosen]
  if(offset>=duration()-.001)offset=0
  const first=offset
  try{
   ctx??=new AudioContext()
   await ctx.resume()
   let cursor=first,started=false
   while(cursor<duration()&&t===token){
    const end=Math.min(duration(),cursor+3)
    const batch=await Promise.all(files.map(async(f,i)=>{
     const at=Math.round(cursor*f.rate),count=Math.min(f.frames,Math.round(end*f.rate))-at
     if(count<=0)return null
     const a=await samples(f,at,count)
     if(t!==token)return null
     remember(f,at,a)
     const buf=ctx.createBuffer(1,a.length,f.rate),node=ctx.createBufferSource(),gain=ctx.createGain()
     buf.copyToChannel(a,0);node.buffer=buf;node.connect(gain);gain.connect(ctx.destination)
     return {node,gain,i}
    }))
    if(t!==token)return
    if(!started){
     started=playing=true;origin=ctx.currentTime+.045-first
     $(deckNow+'Play').textContent='Ⅱ  pause'
     const active=$(page).querySelector('.dmEntry.on .dmFlat');if(active&&deckNow==='library')active.textContent='■'
     const tick=()=>{if(t!==token)return;position();if(offset>=duration()-.00001){stop();offset=0;position()}else requestAnimationFrame(tick)}
     limit=end;requestAnimationFrame(tick)
    }
    if(origin+cursor<ctx.currentTime)origin=ctx.currentTime+.04-cursor
    limit=end
    for(const s of batch)if(s){sources.push(s);s.node.onended=()=>{sources=sources.filter(j=>j!==s)};s.node.start(origin+cursor)}
    mix();redraw();cursor=end
    while(t===token&&origin+cursor-ctx.currentTime>1.6)await new Promise(r=>setTimeout(r,100))
   }
  }catch(e){if(t===token){stop();note(e.message)}}
 }
 function seek(s){const resume=playing;stop();offset=Math.max(0,Math.min(s,duration()));position();if(resume)play()}
 function folderOf(f){return f.group==="digs"?"digs":f.path.replace(/^library\//,'').split('/').slice(0,-1).join('/')}
 function encode(bytes){
  let s=''
  for(let i=0;i<bytes.length;i+=16384)s+=String.fromCharCode(...bytes.subarray(i,i+16384))
  return btoa(s)
 }
 function demoWave(f){
  const a=f.pcm||signal(f,0,f.frames),buf=new ArrayBuffer(44+2*a.length),d=new DataView(buf)
  function tag(pos,s){for(const c of s)d.setUint8(pos++,c.charCodeAt(0))}
  tag(0,'RIFF');d.setUint32(4,buf.byteLength-8,true);tag(8,'WAVEfmt ');d.setUint32(16,16,true)
  d.setUint16(20,1,true);d.setUint16(22,1,true);d.setUint32(24,f.rate,true);d.setUint32(28,2*f.rate,true)
  d.setUint16(32,2,true);d.setUint16(34,16,true);tag(36,'data');d.setUint32(40,2*a.length,true)
  for(let i=0;i<a.length;i++)d.setInt16(44+2*i,Math.round(Math.max(-1,Math.min(1,a[i]))*32767),true)
  return encode(new Uint8Array(buf))
 }
 // Non-destructive renders. All positions are in source seconds.
 function renderEdit(src,hz,opt){
  const start=Math.round(opt.start*hz),last=Math.min(src.length,Math.round(opt.end*hz)),ratio=2**(opt.pitch/12)
  if(!(start>=0&&last>start&&ratio>=.5&&ratio<=2))throw Error('check in, out and pitch')
  const n=Math.ceil((last-start)/ratio)
  if(n>26000000)throw Error('shorten selection')
  const result=new Float32Array(n)
  for(let i=0;i<n;i++){
   const at=Math.min(last-1,start+(opt.reverse?n-1-i:i)*ratio),a=Math.floor(at),frac=at-a
   const gain=Math.min(1,opt.fadeIn?i/(hz*opt.fadeIn):1,opt.fadeOut?(n-1-i)/(hz*opt.fadeOut):1)
   result[i]=(src[a]*(1-frac)+src[Math.min(a+1,last-1)]*frac)*gain
  }
  return result
 }
 function analyse(a,hz){
  // 10 ms energy flux and octave-folded spectral energy using Goertzel filters.
  const hop=Math.round(hz/100),env=[],chroma=Array(12).fill(0)
  let previous=0
  for(let i=0;i+hop<=a.length;i+=hop){
   let sum=0;for(let j=i;j<i+hop;j++)sum+=a[j]*a[j]
   const v=Math.sqrt(sum/hop);env.push(Math.max(0,v-previous));previous=v
  }
  let best=0,bpm=0
  if(env.length>=300)for(let lag=32;lag<=100;lag++){
   let x=0,y=0,z=0
   for(let i=lag;i<env.length;i++){x+=env[i]*env[i-lag];y+=env[i]**2;z+=env[i-lag]**2}
   const score=x/Math.sqrt(y*z||1)
   if(score>best+.01){best=score;bpm=Math.round(6000/lag)}
  }
  const n=Math.min(a.length,Math.round(hz*.16))
  if(n>128)for(let m=36;m<=83;m++){
   const k=2*Math.cos(2*Math.PI*440*2**((m-69)/12)/hz)
   for(let block=0;block<24;block++){
    const at=Math.floor((a.length-n)*block/23)
    let x=0,y=0
    for(let i=0;i<n;i++){const p=a[at+i]+k*x-y;y=x;x=p}
    chroma[m%12]+=Math.sqrt(Math.max(0,x*x+y*y-k*x*y))
   }
  }
  const total=chroma.reduce((x,y)=>x+y,0)
  let key='—',confidence=0
  for(let i=0;i<12;i++)for(const third of [3,4]){
   const triad=[i,(i+third)%12,(i+7)%12].map(j=>chroma[j]/(total||1))
   const v=triad[0]+triad[1]+triad[2]
   if(v>confidence&&Math.min(...triad)>.07){confidence=v;key='c c♯ d e♭ e f f♯ g a♭ a b♭ b'.split(' ')[i]+(third===3?' minor':' major')}
  }
  return (best>.26?bpm:'—')+' bpm · '+(confidence>.46?key:'—')+' · estimate'
 }
 function modal(title){
  const d=el(document.body,'dialog','','studio')
  const h=el(d,'div','','dmTools');el(h,'strong',title);button(h,'close',()=>d.close(),'dmPush')
  d.onclose=()=>{d._stop?.();d.remove()};d.showModal();return d
 }
 async function audioBuffer(f,seconds=600){
  const id=epoch,n=Math.min(f.frames,Math.round(seconds*f.rate))
  if(n>26000000)throw Error('audio exceeds render limit')
  const a=new Float32Array(n)
  for(let i=0;i<n;i+=480000){
   if(id!==epoch)throw Error('audio view changed')
   a.set(await samples(f,i,Math.min(n-i,480000)),i)
  }
  return a
 }
 async function editor(f){
  if(working)return
  stop()
  const id=epoch,d=modal(f.name+' · edit a copy'),status=el(d,'p','reading audio…')
  let source,src
  d._stop=()=>{source?.stop();source=null}
  try{
   src=await audioBuffer(f)
   if(!d.open||id!==epoch)return
   status.textContent=analyse(src.subarray(0,f.rate*30),f.rate)
  }catch(e){status.textContent=e.message;return}
  const lane=el(d,'div','','dmWave'),canvas=el(lane,'canvas')
  const grid=el(d,'div','','editGrid'),fields={}
  const len=sec(f)
  for(const [label,key,value,max,step] of [['in · s','start',0,len,.001],['out · s','end',len,len,.001],['fade in · s','fadeIn',0,len,.01],['fade out · s','fadeOut',0,len,.01],['pitch · st','pitch',0,12,1]]){
   const field=el(el(grid,'label',label),'input');field.type='number';field.min=key==='pitch'?-12:0;field.max=max;field.step=step;field.value=Number(value.toFixed(5));fields[key]=field
  }
  const reverse=el(el(grid,'label','reverse'),'input');reverse.type='checkbox'
  const tools=el(d,'div','','dmTools'),info=el(d,'p','mono wav · pitch also changes duration')
  let rendered
  function update(){
   d._stop();rendered=null
   try{
    const values={reverse:reverse.checked}
    for(const [k,v] of Object.entries(fields)){
     if(!v.value||+v.value<+v.min||+v.value>+v.max+.00001)throw Error('check '+k)
     values[k]=+v.value
    }
    const pcm=renderEdit(src,f.rate,values)
    rendered={pcm,id:'edit',frames:pcm.length,rate:f.rate,name:'edit.wav',group:'files'}
    peakCache.delete('edit');remember(rendered,0,pcm);wave(canvas,rendered,0,pcm.length)
    info.textContent=sec(rendered).toFixed(2)+' s · mono wav · originals stay untouched'
   }catch(e){info.textContent=e.message}
  }
  grid.onchange=update;update()
  button(tools,'▷ preview',async()=>{
   if(!rendered)return
   d._stop();ctx??=new AudioContext();await ctx.resume()
   if(!d.open)return
   const buf=ctx.createBuffer(1,rendered.frames,rendered.rate);buf.copyToChannel(rendered.pcm,0)
   source=ctx.createBufferSource();source.buffer=buf;source.connect(ctx.destination);source.start()
  })
  button(tools,'stop',d._stop)
  button(tools,'save wav ↗',async()=>{
   if(!rendered)return
   try{await bridge({diskMedia:'saveWav',bytes:demoWave(rendered)});info.textContent='saved in music/qennel'}catch(e){info.textContent=e.message}
  },'black dmPush')
  if(!data.local&&data.folders.includes('files'))button(tools,'add to files…',async()=>{
   if(!rendered||id!==epoch)return
   d.close();await putCopy(rendered,'files')
  })
 }
 async function putCopy(f,folder){
  if(working||data.local||!folder||!data.folders.includes(folder)||folder==='loops')return
  const id=epoch
  try{
   if(sec(f)>90)throw Error('trim to 90 seconds or less first')
   if(f.group==='loops')throw Error('use edit to render a mono copy of the loop')
   const name=(f.source?'t'+(f.source.group==='tape'?data.clips[f.cut][1]+1:1)+' clip '+data.clips[f.cut][0]:f.name.replace(/\.[^.]+$/,'')).slice(0,14).trim()+'.wav'
   const raw=demoWave({...f,pcm:f.pcm||await audioBuffer(f)})
   if(epoch!==id)return
   const bytes=Uint8Array.from(atob(raw),c=>c.charCodeAt(0))
   await importFiles([new File([bytes],name,{type:'audio/wav'})],folder)
  }catch(e){note(e.message)}
 }
 function digCopyName(name,folder,rows){
  const max=8
  const stem=name.slice(0,-4).normalize('NFKD').replace(/[\u0300-\u036f]/g,'').replace(/[^a-z0-9_-]+/gi,'').toLowerCase()||'dig'
  const used=new Set(rows.filter(r=>folderOf(r)===folder).map(r=>r.name.replace(/\.[^.]+$/,'').toLowerCase()))
  for(let n=1;;n++){
   const suffix=n===1?'':String(n)
   const key=stem.slice(0,max-suffix.length).trim()+suffix
   if(!used.has(key.toLowerCase()))return key+'.wav'
  }
 }
 async function copyDig(items,folder){
  const id=epoch,reserved=data.rows.slice()
  const files=items.map(f=>{
   const name=digCopyName(f.name,folder,reserved)
   reserved.push({name,path:'library/'+folder+'/'+name})
   // Read each source only after confirmation, one WAV at a time.
   return {name,size:f.bytes,arrayBuffer:async()=>{
    const raw=await bridge({cloudAudio:'read',path:f.path})
    if(epoch!==id)throw Error('view changed')
    return Uint8Array.from(atob(raw),c=>c.charCodeAt(0)).buffer
   }}
  })
  await importFiles(files,folder)
 }
 async function dropLibrary(items,destination){
  const work=items.filter(f=>folderOf(f)!==destination)
  if(!work.length||working||!data.folders.includes(destination)||destination==='loops')return
  if(work.every(f=>f.group==='digs'))return copyDig(work,destination)
  const id=epoch,errors=[],moved=[]
  const existing=new Set(data.rows.filter(f=>folderOf(f)===destination).map(f=>f.name.toLowerCase()))
  working=true;stop()
  try{
   for(const f of work){
    if(id!==epoch){errors.push('view changed · remaining files skipped');break}
    try{
     if(f.group==='loops')throw Error('edit the loop to create a wav copy first')
     if(existing.has(f.name.toLowerCase()))throw Error('name already taken')
     const old=tagKey(f),path='library/'+destination+'/'+f.name
     if(mock){f.path=path;f.group=destination.split('/')[0]}
     else await call('moveAudio',{id:f.id,folder:destination})
     existing.add(f.name.toLowerCase());moved.push(path)
     if(meta[old]){meta[tagKey({path})]=meta[old];delete meta[old]}
    }catch(e){errors.push(f.name+' · '+e.message)}
   }
   if(moved.length&&!mock){
    try{await bridge({catalogue:JSON.stringify(meta)})}catch(e){errors.push(e.message)}
    window.requestMirror?.()
   }
  }finally{working=false}
  if(id===epoch&&moved.length){openPath(destination);lastPath=moved[0];await scan()}
  else if(id!==epoch&&page)await scan()
  note(moved.length+' moved to '+destination+(errors.length?' · '+errors.join(' / '):''))
 }
 let internal=null
 function dragSource(row,f,picks){
  if(page==='library')row.title=f.path+' · drag to a folder'
  row.onmousedown=e=>{
   if(e.button!==0||working||e.target.closest('input,.dmFlat,.star'))return
   const id=epoch,items=picks?.has(f)?[...picks]:[f]
   let badge
   function clear(){badge?.remove();window.removeEventListener('mousemove',move);window.removeEventListener('mouseup',up);window.removeEventListener('blur',clear);internal=null;unmark()}
   function up(u){
    const destination=hover?.dataset.folder,dragging=internal
    clear()
    if(dragging&&destination){
     u.preventDefault()
     if(page!=='library')return putCopy(f,destination)
     if(id!==epoch)return
     if(destination==='digs')return note('drop wav files from finder into digs')
     return dropLibrary(items,destination)
    }
   }
   function move(m){
    if(!m.buttons||id!==epoch)return clear()
    if(Math.hypot(m.clientX-e.clientX,m.clientY-e.clientY)<5)return
    m.preventDefault();internal=f;unmark()
    if(items.length>1){
     badge??=el(document.body,'div',items.length+' selected','soundDragBadge')
     badge.style.left=m.clientX+12+'px';badge.style.top=m.clientY+12+'px'
    }
    const target=document.elementFromPoint?.(m.clientX,m.clientY)?.closest('[data-folder]')
    if(target&&!data.local){hover=target;target.classList.add('dmTarget')}
    // Use native Finder promises once the drag reaches a window edge.
    if(page==='library')return
    if(f.source&&window.innerWidth&&m.clientX>16&&m.clientX<window.innerWidth-16&&m.clientY>16&&m.clientY<window.innerHeight-16)return
    clear()
    const req={diskMedia:'drag',id:f.source?.id||f.id,name:f.name}
    if(f.pcm||mock){req.demoWav=demoWave(f);req.name=f.name.replace(/\.[^.]+$/,'.wav')}
    if(f.source)req.clip=f.cut
    bridge(req).catch(err=>note(err.message))
   }
   window.addEventListener('mousemove',move);window.addEventListener('mouseup',up);window.addEventListener('blur',clear)
  }
 }
 let meta={},filterMode='',duplicates=new Set()
 const tagKey=f=>(mock?'demo/':'')+f.path
 function tags(f){return meta[tagKey(f)]||{}}
 function editTags(f){
  const d=modal(f.name),old=tags(f)
  const fav=el(el(d,'label',' favourite '),'input');fav.type='checkbox';fav.checked=!!old.fav
  const collection=el(d,'input');collection.placeholder='collection';collection.value=old.collection||''
  const text=el(d,'input');text.placeholder='tags, comma separated';text.value=old.tags||''
  const submit=button(d,'save',async()=>{
   meta[tagKey(f)]={fav:fav.checked,collection:collection.value.trim(),tags:text.value.trim()}
   if(!mock)try{await bridge({catalogue:JSON.stringify(meta)})}catch(e){note(e.message);return}
   d.close();$(page)._fill?.()
  },'black')
 }
 async function sessionPanel(){
  const d=modal('sessions'),status=el(d,'p','save the active tape and all files visible in disk mode. restore opens a new copy on your mac.')
  const controls=el(d,'div','','dmTools'),list=el(d,'div')
  let active=false
  async function task(label,fn){
   if(active||working)return
   stop();active=working=true;status.textContent=label
   try{await fn()}catch(e){status.textContent=e.message}finally{active=working=false}
  }
  if(data.rows&&!data.local){
   const input=el(controls,'input');input.placeholder='session name'
   button(controls,'save session',()=>task('copying and verifying…',async()=>{
    if(mock){status.textContent='demo · use disk mode to create a verified backup';return}
    const result=await call('snapshot',{name:input.value.trim()||'session'})
    status.textContent=result.count+' files verified';await refresh()
   }),'black')
   button(controls,'export 4 stems ↗',()=>task('exporting…',async()=>{
    if(mock){status.textContent='stem export requires a real tape';return}
    await call('stems');status.textContent='four aligned wav files in music/qennel'
   }))
  }
  if(data.local)button(controls,'export 4 stems ↗',()=>task('exporting…',async()=>{await call('stems');status.textContent='stems exported'}))
  async function refresh(){
   list.replaceChildren()
   if(mock){el(list,'p','demo · no device writes');return}
   const rows=await call('sessions')
   if(!rows.length)el(list,'p','no saved sessions yet')
   for(const r of rows){
    const line=el(list,'div','','dmTools sessionRow')
    el(line,'span',r.name+' · '+r.date.slice(0,16).replace('T',' ')+' · '+r.count+' files')
    button(line,'open',()=>{if(working)return;d.close();scan(false,r.id)},'dmPush')
    button(line,'restore to mac',()=>task('verifying…',async()=>{await call('restoreMac',{session:r.id});status.textContent='restored in music/qennel'}))
    if(data.rows&&!data.local)button(line,'sync…',()=>task('comparing file contents…',async()=>{
     const plan=await call('syncPlan',{session:r.id})
     status.textContent=plan.same.length+' matching · '+plan.skipped.length+' skipped (loop, conflict or missing folder) · '+plan.missing.length+' to add'
     if(plan.missing.length&&await confirmAction('copy missing sounds to op-1?',plan.missing.join('\n')+'\nno replacements or deletions.')){
      await call('syncApply',{session:r.id,approved:plan.missing})
      d.close();working=false;await scan();note('sync complete · eject before leaving disk mode')
     }
    }))
   }
  }
  try{await refresh()}catch(e){status.textContent=e.message}
 }
 function cutFile(i){
  const [id,ch,start,end]=data.clips[i],source=tracks()[ch]
  return {id:'cut'+i,name:'track_'+(ch+1)+'_clip_'+id+'.wav',group:'cut',source,start,frames:end-start,rate,cut:i,bytes:(end-start)*2+44}
 }
 let previewCut=null,openFolders=new Set(['files']),lastPath='',seq=0
 function pickCut(i){
  previewCut=cutFile(i)
  $('audio')._select?.(previewCut)
 }
 function focusDeck(deck){
  if(deck===deckNow)return
  stop();saved[deckNow]=offset;deckNow=deck;offset=saved[deck]||0
  mix();position()
 }
 function transport(p,deck){
  button(p,'▷  play',()=>{focusDeck(deck);play()},'black').id=deck+'Play'
  button(p,'↤',()=>{focusDeck(deck);seek(0)}).title='return to start'
  el(p,'span',clock(saved[deck]||0)+' / '+clock(deck==='tape'?tapeLength():chosen?sec(chosen):0),'dmTime').id=deck+'Clock'
 }
 // Store fractions of the usable area. Zero follows the responsive default.
 let layout=[/*audio-layout*/]
 if(layout.length!==3)layout=[0,0,0]
 const clamp=(v,min,max)=>Math.max(min,Math.min(max,v))
 function dimensions(w,h,ratios,anchor=0){
  const small=h<=720,space=Math.max(334,h-(small?188:224))
  const minTrack=small?32:36,maxTrack=Math.max(minTrack,(space-(small?206:224))/4)
  const track=clamp(ratios[2]?space*ratios[2]/4:Math.min(small?48:90,h*(small?.064:.072)),minTrack,maxTrack)
  const minSide=130,minList=245,minPreview=w<980?270:310
  let side=ratios[0]?ratios[0]*w:clamp(w*.16,150,265)
  let preview=ratios[1]?ratios[1]*w:(w-side)/2.1
  if(anchor===1)preview=clamp(preview,minPreview,w-minSide-minList)
  side=clamp(side,minSide,w-minList-(anchor===1?preview:minPreview))
  preview=clamp(preview,minPreview,w-side-minList)
  return {side,preview,track,space}
 }
 function splitters(p,dock){
  if(!dock.getBoundingClientRect)return
  const handles=[],names=['folders','preview','tape']
  let drag=null,frame=0
  const save=()=>bridge({audioLayout:layout.slice()}).catch(()=>note('layout could not be saved'))
  function paint(){
   const w=dock.clientWidth,h=window.innerHeight
   if(!w)return
   const d=dimensions(w,h,layout,drag?.i===0?1:0)
   p.style.setProperty('--dm-track',d.track+'px')
   dock.style.setProperty('--tree',d.side+'px')
   dock.style.setProperty('--preview',d.preview+'px')
   const top=dock.getBoundingClientRect().top+p.scrollTop
   const available=Number.isFinite(top)?h-top-6:d.space-4*d.track
   dock.style.height=Math.max(h<=720?206:224,available)+'px'
   const values=[d.side/w,d.preview/w,4*d.track/d.space]
   handles.forEach((e,i)=>e.setAttribute('aria-valuenow',Math.round(values[i]*100)))
   if(!frame)frame=requestAnimationFrame(()=>{frame=0;if(p._layout===paint)redraw()})
   return {w,d,values}
  }
  p._layout=paint
  names.forEach((name,i)=>{
   const e=el(dock,'div','','dmSplit dmSplit'+i)
   handles.push(e)
   e.tabIndex=0;e.title='resize '+name+' · double-click to reset'
   e.setAttribute('role','separator');e.setAttribute('aria-label','resize '+name)
   e.setAttribute('aria-orientation',i===2?'horizontal':'vertical')
   const axis=i===2?'clientY':'clientX'
   const begin=ev=>{
    const {w,d,values}=paint()
    drag={i,start:ev[axis],value:values[i],scale:i===2?d.space:i===1?-w:w,values}
   }
   function move(delta){
    if(i!==2)layout[1-i]=drag.values[1-i]
    layout[i]=clamp(drag.value+delta/drag.scale,.01,.99)
    layout[i]=paint().values[i]
   }
   // WebKit can extend a selection across canvases despite pointer capture.
   e.onmousedown=ev=>ev.preventDefault()
   e.onselectstart=ev=>ev.preventDefault()
   e.onpointerdown=ev=>{
    if(ev.button!==0||drag)return
    ev.preventDefault()
    e.focus({preventScroll:true})
    window.getSelection()?.removeAllRanges()
    begin(ev);e.setPointerCapture(ev.pointerId)
    e.dataset.drag='true'
   }
   e.onpointermove=ev=>{if(drag?.i===i&&e.hasPointerCapture(ev.pointerId))move(ev[axis]-drag.start)}
   e.onpointerup=e.onpointercancel=e.onlostpointercapture=()=>{
    if(drag?.i!==i)return
    delete e.dataset.drag
    window.getSelection()?.removeAllRanges()
    drag=null;save()
   }
   e.ondblclick=()=>{layout[i]=0;paint();save()}
   e.onkeydown=ev=>{
    const keys=i===2?['ArrowUp','ArrowDown']:['ArrowLeft','ArrowRight']
    if(!keys.includes(ev.key)&&ev.key!=='Enter')return
    ev.stopPropagation();ev.preventDefault()
    if(ev.key==='Enter')return e.ondblclick()
    begin(ev);move(ev.key===keys[0]?-12:12);drag=null;save()
   }
  })
  paint()
 }
 let closeLibraryDig=null
 function library(p){
  const files=data.rows.filter(f=>f.group!=='tape'&&f.group!=='digs')
  const digFiles=data.rows.filter(f=>f.group==='digs')
  const favourite=f=>f.group==='digs'?!!window.digFavourite?.(f.path):!!tags(f).fav
  if(!data.folders.length)el(p,'p','load library.knl and re-enter disk mode to browse library folders.')
  const dock=el(p,'div','','dmBrowser'),left=el(dock,'div','','dmTree'),middle=el(dock,'div','','dmMiddle'),panel=el(dock,'div','','dmInspect')
  if(page!=='library')splitters(p,dock)
  let digButton,digTarget,alignDig
  function toggleLibraryDig(){
   if(closeLibraryDig)return closeLibraryDig()
   if(working)return
   stop();window.stopAudition?.()
   dock.classList.add('digOnly')
   digButton.setAttribute('aria-pressed','true')
   const rect=node=>{
    const {x,y,width,height}=node.getBoundingClientRect()
    return [x,y,width,height].map(Math.round)
   }
   const layout=dig=>{
    const clip=left.getBoundingClientRect(),libraryTargets={}
    for(const node of left.querySelectorAll('[data-folder]')){
     const box=node.getBoundingClientRect(),top=Math.max(box.top,clip.top),bottom=Math.min(box.bottom,clip.bottom)
     if(bottom>top)libraryTargets[node.dataset.folder]=[box.left,top,box.width,bottom-top]
    }
    return {dig,frame:rect(middle),editor:[0,0,0,0],libraryTargets}
   }
   const align=()=>{if(closeLibraryDig===close)bridge(layout('layout')).catch(()=>{})}
   const observer=new ResizeObserver(align)
   let dirty=false,highlight=null,pending=Promise.resolve()
   const reserved=files.slice(),originals=new Set(digFiles.map(f=>f.name))
   function counters(){
    digTarget.querySelector('.num').textContent=String(originals.size)
    left.querySelector('.fileSources button .num').textContent=String(reserved.length)
    for(const row of left.querySelectorAll('.dmBranch[data-folder]')){
     const path=row.dataset.folder
     row.lastElementChild.textContent=String(reserved.filter(f=>folderOf(f)===path||folderOf(f).startsWith(path+'/')).length)
    }
   }
   function drop({mode,name,bytes,x,y,folder}){
    highlight?.classList.remove('dmTarget')
    highlight=mode==='hover'?document.elementFromPoint(x,y)?.closest('.dmTree [data-folder]'):null
    highlight?.classList.add('dmTarget')
    if(mode==='error')note('could not read wav')
    if(mode!=='file'||!folder)return
    pending=pending.then(async()=>{
     const saved=await bridge({diskMedia:'saveDig',cloud:true,name,bytes})
     dirty=true
     originals.add(saved)
     window.refreshCloudAudio?.()
     if(folder!=='digs'){
      const short=digCopyName(saved,folder,reserved)
      try{await bridge({diskMedia:'drop',cloud:true,folder,name:short,bytes})}
      catch(e){throw Error('saved in digs · '+folder+' failed · '+e.message)}
      reserved.push({name:short,path:'library/'+folder+'/'+short})
      window.requestMirror?.()
      note(short+' in '+folder+' · original in digs')
     }else note('saved in digs')
    }).catch(e=>note(e.message)).finally(()=>{
     if(closeLibraryDig!==close){window.reloadMirroredLibrary?.();return}
     counters()
    })
    return pending
   }
   function close(refresh=true){
    closeLibraryDig=alignDig=null
    observer.disconnect()
    left.removeEventListener('scroll',align)
    window.removeEventListener('resize',align)
    if(window.sampleDrop===drop)delete window.sampleDrop
    bridge({dig:'close'}).catch(()=>{})
    dock.classList.remove('digOnly')
    highlight?.classList.remove('dmTarget')
    digButton.setAttribute('aria-pressed','false')
    if(dirty&&refresh)queueMicrotask(()=>window.reloadMirroredLibrary?.())
   }
   closeLibraryDig=close;alignDig=()=>{counters();align()}
   window.sampleDrop=drop
   bridge(layout('open')).catch(e=>{if(closeLibraryDig===close){close();note(e.message)}})
   observer.observe(middle);observer.observe(left)
   left.addEventListener('scroll',align)
   window.addEventListener('resize',align)
  }
  left.addEventListener?.('click',e=>{if(e.target.closest('button')&&!e.target.closest('.dmDig,.dmBranch .dmFlat'))closeLibraryDig?.()},true)
  panel.addEventListener?.('click',e=>{if(e.target.closest('button'))closeLibraryDig?.()},true)
  const bar=el(middle,'div','','dmTools')
  const search=el(bar,'input');search.type='search';search.placeholder='search library';search.value=filter
  const picker=el(bar,'input');picker.type='file';picker.hidden=true;picker.multiple=true;picker.accept='.aif,.aiff,.wav'
  picker.onchange=()=>{importFiles([...picker.files],group);picker.value=''}
  const add=button(bar,'+ import',()=>picker.click(),'dmPush')
  const cloudView=page==='library'
  const onDevice=f=>window.mirrorMatches?.has(('library/'+f.path.replace(/^library\//,'')).normalize('NFC').toLowerCase())
  if(filterMode==='device'&&(!cloudView||!window.mirrorMatches))filterMode=''
  const mode=el(bar,'select');mode.setAttribute('aria-label','filter sounds')
  for(const [v,t] of [['','all'],['stars','favourites'],...(cloudView?[['device','on device']]:[]),['dup','duplicates'],...Array.from(new Set(files.map(f=>tags(f).collection).filter(Boolean))).map(c=>['c:'+c,c])]){
   const option=el(mode,'option',t);option.value=v;if(v==='device')option.disabled=!window.mirrorMatches
  }
  mode.value=filterMode
  mode.onchange=async()=>{
   const id=epoch
   filterMode=mode.value
   if(filterMode==='dup'){
    try{
     note('checking file contents…')
     const hashes=mock?Object.fromEntries(files.map(f=>[f.id,f.id])):await call('hashes')
     if(id!==epoch)return
     const counts=new Map()
     for(const h of Object.values(hashes))counts.set(h,(counts.get(h)||0)+1)
     duplicates=new Set(files.filter(f=>counts.get(hashes[f.id])>1).map(f=>f.id))
     note(duplicates.size+' identical files · no files removed')
    }catch(e){note(e.message);mode.value=filterMode=''}
   }
   tree();fill()
  }
  const list=el(middle,'div','','dmList')
  const batch=cloudView?el(middle,'div','','dmBatch'):null
  const picks=new Set()
  async function favouriteRows(items,on){
   try{
    if(items[0].group==='digs')await window.setDigFavourites(items.map(f=>f.path),on)
    else{
     const next={...meta}
     for(const f of items)next[tagKey(f)]={...tags(f),fav:on}
     if(!mock)await bridge({catalogue:JSON.stringify(next)})
     meta=next
    }
    if(page==='library'){const top=list.scrollTop;picks.clear();tree();fill();list.scrollTop=top}
   }catch(e){note(e.message)}
  }
  let rows=[]
  function tree(){
   left.replaceChildren()
   if(cloudView){
    if(!mock&&$('openDig')?.hidden===false){
     digButton=button(left,'dig.au',toggleLibraryDig,'dmDig')
     digButton.setAttribute('aria-pressed',String(!!closeLibraryDig))
     el(left,'hr')
    }
    const section=el(left,'div','','fileSources')
    el(section,'small','library')
    function source(key,title,glyph,n){
     const selected=!group&&filterMode===key
     const b=button(section,'',()=>{
      group=filter=search.value=''
      mode.value=key;mode.onchange()
     },selected?'active':'')
     b.setAttribute('aria-pressed',String(selected));b.setAttribute('aria-label',title)
     b.disabled=key==='device'&&!window.mirrorMatches
     if(key==='device')b.title=b.disabled?window.diskCompareHint||'connect in disk mode to compare files':window.mirrorDetail||'verified on disk'
     if(glyph)b.append(icon(glyph));else el(b,'span','★')
     el(b,'span',title);el(b,'span',b.disabled?'—':String(n),'num')
    }
    source('','all sounds','grid',files.length)
    source('stars','favourites','',files.filter(f=>tags(f).fav).length)
    source('device','on device','cpu',files.filter(onDevice).length)
    if(!mock){
     const digs=button(section,'',()=>{group='digs';filter=filterMode=mode.value=search.value='';tree();fill()},group==='digs'?'active':'')
     digTarget=digs;digs.dataset.folder='digs';digs.title='drop wav files · shared with drum and sampler'
     digs.setAttribute('aria-pressed',String(group==='digs'))
     digs.append(icon('disc'));el(digs,'span','digs');el(digs,'span',String(digFiles.length),'num')
    }
    source('dup','duplicates','stack',filterMode==='dup'?duplicates.size:'')
    el(left,'hr')
   }
   const top=el(left,'div','','dmTools')
   if(cloudView)el(top,'small','folders')
   else {
    const root=button(top,'library',()=>{group=filter=search.value='';tree();fill()},'dmRoot'+(!group?' on':''))
    root.title='show all sounds · '+files.length
    root.setAttribute('aria-pressed',String(!group))
    if(!group)el(top,'span','all · '+files.length,'dmQuiet dmPush')
   }
   search.placeholder='search '+(group.split('/').pop()||'library')
   function branch(path,depth){
    const kids=data.folders.filter(x=>x.startsWith(path+'/')&&x.split('/').length===depth+2)
    const r=el(left,'div','','dmBranch'+(path===group?' on':''))
    r.style.paddingLeft=depth*13+'px'
    if(path!=='loops')r.dataset.folder=path
    const twist=button(r,kids.length?(openFolders.has(path)?'▾':'▸'):'',()=>{
     if(openFolders.has(path))openFolders.delete(path);else openFolders.add(path)
     tree();alignDig?.()
    },'dmFlat')
    twist.disabled=!kids.length;twist.title='toggle '+path
    twist.setAttribute('aria-expanded',String(openFolders.has(path)))
    const name=button(r,path.split('/').pop(),()=>{
     if(cloudView)mode.value=filterMode=''
     group=path;filter=search.value='';openFolders.add(path);tree();fill()
    },'dmFolder')
    name.title=path
    el(r,'span',String(files.filter(f=>folderOf(f)===path||folderOf(f).startsWith(path+'/')).length))
    if(openFolders.has(path))for(const k of kids)branch(k,depth+1)
   }
   for(const k of groups)if(data.folders.includes(k))branch(k,0)
   const bottom=el(left,'div','','dmFolderFooter')
   if(!data.local&&group.split('/')[0]==='files')button(bottom,'+ folder',()=>{
    const field=el(bottom,'input');field.placeholder='name ↵';field.maxLength=14;field.focus()
    field.onkeydown=e=>{if(e.key==='Escape')field.remove();if(e.key==='Enter'){const name=field.value.trim();field.remove();newFolder(name)}}
    field.onblur=()=>field.remove()
   },'dmFlat')
   add.title=group?'import into '+group:'select a destination folder to import'
   add.disabled=!!data.local||group==='loops'||(!data.folders.includes(group)&&group!=='digs')
   if(add.disabled)delete middle.dataset.folder;else middle.dataset.folder=group
  }
  function renameInList(label,f){
   if(working||closeLibraryDig||f.group==='digs'||f.source||data.local||label.hidden)return
   select(f);stop()
   const stem=f.name.replace(/\.[^.]+$/,'')
   const input=document.createElement('input')
   input.className='dmRename';input.value=stem;input.maxLength=['clips','loops'].includes(f.group)?14:42
   input.setAttribute('aria-label','rename '+f.name)
   input.title='return to rename · escape to cancel'
   label.replaceWith(input)
   function cancel(){input.onblur=null;input.replaceWith(label)}
   input.onblur=cancel
   input.onkeydown=e=>{
    e.stopPropagation()
    if(e.isComposing)return
    if(e.key==='Escape'){e.preventDefault();cancel();return}
    if(e.key!=='Enter')return
    e.preventDefault()
    const name=input.value.trim()
    if(name===stem)return cancel()
    if(!valid(name,input.maxLength)){note('use a short name · letters, digits, spaces, dots, underscores or hyphens');return}
    if(files.some(other=>other!==f&&folderOf(other)===folderOf(f)&&other.name.replace(/\.[^.]+$/,'').toLowerCase()===name.toLowerCase())){note('name already taken');return}
    cancel()
    return action('rename',{id:f.id,name})
   }
   input.focus();input.select()
  }
  function select(f,listen=false){
   const same=chosen===f
   if(!same){
    if(deckNow==='library'){stop();offset=0}
    saved.library=0;chosen=f
   }
   list.querySelectorAll('.dmEntry').forEach((r,i)=>r.classList.toggle('on',rows[i]===f))
   if(!same||!panel.children.length){
    panel.replaceChildren()
    if(!f){el(panel,'span','select a sound to preview','dmQuiet');return}
    const title=el(panel,'div','','dmTitle')
    const n=el(title,'strong',f.group==='digs'?window.digLabel(window.digInfo(f.name)):f.name);n.title=f.path||f.name
    el(title,'span',f.source?'tape · read only':(f.rate/1000)+' khz')
    dragSource(n,f,picks)
    const lane=el(panel,'div','','dmWave')
    wave(el(lane,'canvas'),f,0,f.frames);if(!listen)prime(f)
    el(lane,'i','','dmHead')
    lane.onclick=e=>{focusDeck('library');seek((e.clientX-lane.getBoundingClientRect().left)/lane.clientWidth*sec(f))}
    const controls=el(panel,'div','','dmTools')
    transport(controls,'library')
    button(controls,'edit',()=>editor(f))
    button(controls,'sample',()=>{stop();window.openSamples({name:f.name,truncated:sec(f)>30,load:()=>audioBuffer(f,30),rate:f.rate})})
    if(!f.source&&f.group!=='digs')button(controls,cloudView?'tags':tags(f).fav?'★':'☆',()=>editTags(f)).title='favourite, collection and tags'
    if(f.source)button(controls,'export ↗',()=>action('clip',{id:f.source.id,clip:f.cut}),'dmPush')
    else {
     button(controls,'export ↗',()=>action('export',{id:f.id}),'dmPush')
     const actions=el(panel,'div','','dmTools');actions.hidden=!!data.local||f.group==='digs'
     if(!cloudView){
     const input=el(actions,'input');input.value=f.name.replace(/\.[^.]+$/,'');input.maxLength=['clips','loops'].includes(f.group)?14:42;input.setAttribute('aria-label','file name')
     const rename=()=>action('rename',{id:f.id,name:input.value})
     input.onkeydown=e=>{if(e.key==='Enter')rename()}
     button(actions,'rename…',rename,'dmFlat')
     }
     button(actions,'delete…',()=>action('delete',{id:f.id}),'dmFlat')
    }
    position()
   }
   if(listen){focusDeck('library');play()}
  }
  p._select=select
  let digSort='name',digOrder=1
  function fill(){
   list.replaceChildren()
   const digs=group==='digs'
   list.dataset.digs=String(digs)
   rows=(digs?digFiles:files).filter(f=>(!group||folderOf(f)===group||folderOf(f).startsWith(group+'/'))&&searchLabel([f.path,tags(f).tags,tags(f).collection].join(' ')).includes(searchLabel(filter.trim()))&&(!filterMode||(filterMode==='stars'?favourite(f):filterMode==='device'?onDevice(f):filterMode==='dup'?duplicates.has(f.id):'c:'+tags(f).collection===filterMode))).sort((a,b)=>a.name.localeCompare(b.name,undefined,{numeric:true}))
   const paths=!group||rows.some(f=>folderOf(f)!==group)
   list.scrollTop=0
   const labels=el(list,'div','','dmLabels')
   const info=digs?new Map(rows.map(f=>[f,window.digInfo(f.name)])):null
   const checks=[]
   const ordinary={name:f=>f.name.replace(/\.[^.]+$/,''),folder:folderOf,origin:f=>mock?'demo':'icloud',size:f=>f.bytes,
    status:f=>mock?'demo':!window.mirrorMatches?(window.opDiskBusy?'checking':'offline'):window.mirrorConflicts?.has(f.path.normalize('NFC').toLowerCase())?'conflict':onDevice(f)?'on op-1':'icloud only'}
   const columns=digs?{name:f=>window.digLabel(info.get(f)),artist:f=>info.get(f).artist,bpm:f=>info.get(f).bpm,bars:f=>info.get(f).bars,key:f=>info.get(f).key}:ordinary
   function checkbox(parent,title,fn){
    const box=el(parent,'input');box.type='checkbox';box.setAttribute('aria-label',title)
    box.onchange=()=>{fn(box.checked);syncSelection()}
    return box
   }
   let master
   function syncSelection(){
    master.checked=!!rows.length&&picks.size===rows.length
    master.indeterminate=picks.size>0&&!master.checked
    for(const [box,f] of checks)box.checked=picks.has(f)
    batch.replaceChildren();batch.hidden=!picks.size
    if(!picks.size)return
    const items=[...picks],add=items.some(f=>!favourite(f))
    el(batch,'span',items.length+' selected')
    button(batch,add?'favourite':'remove favourites',()=>favouriteRows(items,add))
    button(batch,'clear',()=>{picks.clear();syncSelection()})
   }
   if(cloudView){
    const visible=new Set(rows)
    for(const f of picks)if(!visible.has(f))picks.delete(f)
    master=checkbox(labels,'select visible sounds',on=>{picks.clear();if(on)rows.forEach(f=>picks.add(f))})
    master.disabled=!rows.length
    el(labels,'span','')
    if(!columns[digSort]){digSort='name';digOrder=1}
    const value=columns[digSort]
    rows.sort((a,b)=>digOrder*String(value(a)).localeCompare(String(value(b)),undefined,{numeric:true}))
    for(const key of Object.keys(columns)){
     const b=button(labels,key+(digSort===key?(digOrder===1?' ↑':' ↓'):''),()=>{
      digOrder=digSort===key?-digOrder:1;digSort=key;fill()
     })
     if(digSort===key)b.setAttribute('aria-sort',digOrder===1?'ascending':'descending')
    }
   }else for(const t of ['','name','time','size'])el(labels,'span',t)
   if(!rows.length)el(list,'p',filter?'no matching files':!group?'no sounds yet':group==='loops'?'no loops yet':'drop wav or aiff here','dmQuiet')
   for(const f of rows){
    const r=el(list,'div','','dmEntry')
    r.onclick=()=>{select(f);focusDeck('library')};r.title=f.path+' · drag to finder';dragSource(r,f,picks)
    if(cloudView){
     r.onclick=e=>{if(e.detail!==2&&!e.target.closest('input,.star'))select(f,true)}
     checks.push([checkbox(r,'select '+f.name,on=>on?picks.add(f):picks.delete(f)),f])
     const fav=favourite(f)
     const star=button(r,fav?'★':'☆',()=>favouriteRows([f],!fav),'star')
     star.setAttribute('aria-pressed',String(fav));star.setAttribute('aria-label','favourite '+f.name)
     const label=button(r,columns.name(f),()=>{},'dmName')
     label.title=f.name
     if(!f.source&&f.group!=='digs'&&!data.local){
      label.title+=' · double-click to rename'
      label.ondblclick=()=>renameInList(label,f)
      label.onkeydown=e=>{if(e.key==='Enter'||e.key==='F2'){e.preventDefault();e.stopPropagation();renameInList(label,f)}}
      r.rename=()=>renameInList(label,f)
     }
     for(const key of Object.keys(columns).slice(1)){
      const text=key==='size'?(f.bytes<1048576?Math.ceil(f.bytes/1024)+' kb':(f.bytes/1048576).toFixed(1)+' mb'):columns[key](f)
      el(r,'span',text).title=text
     }
     continue
    }
    button(r,'▷',e=>{e.stopPropagation();select(f,true)},'dmFlat').setAttribute('aria-label','play '+f.name)
    const label=el(r,'div',(tags(f).fav?'★ ':'')+f.name)
    if(paths){
     r.dataset.path=folderOf(f)
     const path=el(label,'span',r.dataset.path,'dmPath')
     path.title=r.dataset.path
    }
    el(r,'span',clock(sec(f)))
    el(r,'span',f.bytes<1048576?Math.ceil(f.bytes/1024)+' kb':(f.bytes/1048576).toFixed(1)+' mb')
   }
   if(cloudView)syncSelection()
   select(rows.find(f=>f.path===lastPath)|| (rows.includes(chosen)?chosen:rows[0]));lastPath=''
  }
  search.oninput=()=>{filter=search.value;fill()}
  p._fill=()=>{draw()}
  if(cloudView)p._updateSources=()=>{
   if(page!=='library'||!data.folders||!left.isConnected)return
   const device=mode.querySelector('option[value=device]');if(device)device.disabled=!window.mirrorMatches
   if(!window.mirrorMatches&&filterMode==='device'){mode.value=filterMode='';fill()}
   tree();alignDig?.()
  }
  tree();fill()
  if(cloudView)p._rename=()=>list.querySelector('.dmEntry.on')?.rename?.()
  p._move=dir=>{if(!rows.length)return;const next=rows[Math.min(rows.length-1,Math.max(0,rows.indexOf(chosen)+dir))];if(next!==chosen)select(next,true);list.querySelector('.on')?.scrollIntoView({block:'nearest'})}
 }
 function openPath(path){
  group=path;filter=''
  let s=''
  for(const part of path.split('/')){s=s?s+'/'+part:part;openFolders.add(s)}
 }
 const valid=(s,max=14)=>s.length<=max&&/^[a-z0-9_-][a-z0-9_. -]*$/i.test(s)&&!/[. ]$/.test(s)
 async function newFolder(name){
  if(working||!page)return
  if(!valid(name))return note('use a short folder name · 1–14 characters')
  const path=group+'/'+name
  if(data.folders.some(d=>d.toLowerCase()===path.toLowerCase()))return note('name already taken')
  working=true
  try{
   if(mock)data.folders.push(path)
   else {await call('folder',{folder:group,name});window.requestMirror?.()}
   openPath(path)
  }catch(e){note(e.message);return}finally{working=false}
  await scan()
 }
 async function importFiles(files,folder){
  if(folder==='digs'&&page==='library'&&!mock&&!working&&files.length){
   working=true;stop()
   let result
   try{const names=await window.saveDigs(files);result='saved in digs · '+names.length}
   catch(e){result=e.message}
   finally{working=false}
   if(page==='library'){openPath('digs');await scan();note(result)}
   return
  }
  if(data.local||!files.length||working||!page||!data.folders?.includes(folder)||folder==='loops')return
  const id=epoch,mode=mock
  if(!mode&&!(await confirmAction('import '+files.length+' to '+folder+'?',files.map(f=>f.name).join('\n')+(page==='library'?'\n\nalso copied to the op-1 in disk mode · existing files kept.':'\n\nexisting files will be kept. eject before leaving disk mode.'))))return
  if(id!==epoch)return
  working=true;stop()
  let done=0,errors=[]
  try{
   for(const file of files){
    if(id!==epoch)break
    try{
     const name=file.name,stem=name.replace(/\.[^.]+$/,'')
     if(!/\.(aiff?|wav)$/i.test(name)||file.size>64000000||!valid(stem,folder==='clips'?14:42))throw Error('use wav or aiff · short name required')
     if(data.rows.some(f=>folderOf(f)===folder&&f.name.replace(/\.[^.]+$/,'').toLowerCase()===stem.toLowerCase()))throw Error('name already taken')
     note('reading '+name+'…')
     const raw=await file.arrayBuffer()
     if(id!==epoch)break
     if(mode){
      ctx??=new AudioContext()
      const audio=await ctx.decodeAudioData(raw)
      if(audio.duration>90||audio.numberOfChannels>2)throw Error('up to 90 seconds, mono or stereo')
      if(id!==epoch)break
      const pcm=audio.getChannelData(0).slice()
      if(audio.numberOfChannels===2){const right=audio.getChannelData(1);for(let i=0;i<pcm.length;i++)pcm[i]=(pcm[i]+right[i])/2}
      data.rows.push({id:'import'+(++seq),name,group:folder.split('/')[0],frames:pcm.length,rate:audio.sampleRate,pcm,path:folder+'/'+name,bytes:file.size})
     }else {await call('drop',{name,folder,bytes:encode(new Uint8Array(raw))})}
     done++;lastPath=(mode?'':'library/')+folder+'/'+name
    }catch(err){errors.push(file.name+' · '+err.message)}
   }
  }finally{working=false;if(done&&!mode&&folder&&page==='library')window.requestMirror?.()}
  if(id!==epoch){if(page)scan();return}
  if(done){openPath(folder);await scan()}
  note((mode?'demo · ':'')+done+' added to '+folder+(errors.length?' · '+errors.join(' / '):mode?' · temporary files only':page==='library'?' · icloud drive':' · eject to apply'))
 }
 let hover
 function unmark(){hover?.classList.remove('dmTarget');hover=null}
 for(const kind of ['dragover','drop','dragleave'])window.addEventListener(kind,e=>{
  if(!page||document.querySelector('#sampleStudio[open]'))return
  e.preventDefault();e.stopImmediatePropagation()
  if(kind==='dragleave'){if(!e.relatedTarget)unmark();return}
  const target=e.target.closest('[data-folder]')
  unmark()
  if(!target||data.local){
   if(kind==='dragover'&&!working){e.dataTransfer.dropEffect='copy';return}
   if(kind==='drop'&&!working&&wavDrop([...e.dataTransfer.files])){
    stop();return dropFiles([...e.dataTransfer.files])
   }
   e.dataTransfer.dropEffect='none';if(kind==='drop')note('drop on clips, recordings or a folder in files');return}
  if(kind==='dragover'){e.dataTransfer.dropEffect='copy';hover=target;target.classList.add('dmTarget');return}
  return importFiles([...e.dataTransfer.files],target.dataset.folder)
 },true)
 function tape(p){
  const length=tapeLength(),bar=p.querySelector('.dmBar')||p
  transport(bar,'tape')
  el(bar,'span',tapeLabel(),'dmPush').id='tapeWaveStatus'
  const minus=button(bar,'−',()=>viewport(zoom/2,.5,0),'dmFlat')
  const plus=button(bar,'+',()=>viewport(zoom*2,.5,0),'dmFlat')
  minus.title='zoom out';plus.title='zoom in'
  const ruler=el(p,'div','','dmRuler')
  for(let j=0;j<=10;j++)el(ruler,'span',clock(j*length/10))
  const [loop,a,b]=data.markers
  if(loop&&a>=0&&b>a&&b<=length*rate){const m=el(ruler,'i','','dmLoop');m.style.left=a/rate/length*100+'%';m.style.width=(b-a)/rate/length*100+'%';m.title='loop · '+clock(a/rate)+' – '+clock(b/rate)}
  const jump=e=>{focusDeck('tape');const r=e.currentTarget.getBoundingClientRect();seek((pan+(e.clientX-r.left)/r.width/zoom)*length)}
  ruler.onclick=jump
  const lanes=el(p,'div','','dmTracks'),regions=[]
  p._lights=tapeLights(regions)
  function selection(){
   lanes.querySelectorAll('.dmClip').forEach(x=>x.classList.toggle('on',clip>=0&&+x.dataset.cut===clip))
  }
  tracks().forEach((f,i)=>{
   const r=el(lanes,'div','','dmTrack'),buttons=el(r,'div','','dmControls')
   el(buttons,'strong','0'+(i+1))
   const mute=button(buttons,'m',()=>{muted.has(i)?muted.delete(i):muted.add(i);mute.classList.toggle('black',muted.has(i));mix()},muted.has(i)?'black':'')
   mute.title='mute track '+(i+1)
   const s=button(buttons,'s',()=>{solo=solo===i?-1:i;lanes.querySelectorAll('.solo').forEach((b,j)=>b.classList.toggle('black',j===solo));mix()},'solo'+(solo===i?' black':''))
   s.title='solo track '+(i+1)
   const lane=el(r,'div','','dmLane');lane.onclick=jump
   el(lane,'i','','dmHead')
   const cuts=data.indexed?data.clips:[[0,i,0,f.frames]]
   cuts.forEach(([id,ch,start,end],j)=>{
    if(ch!==i)return
    const b=button(lane,'',e=>{if(data.indexed){e.stopPropagation();clip=j;focusDeck('tape');selection();pickCut(j);redraw();seek(start/rate)}},'dmClip')
    regions.push({start,end,lane:i,button:b,lit:false,f})
    if(data.indexed)dragSource(b,cutFile(j))
    b.dataset.cut=data.indexed?j:-1;b.title='track '+(i+1)+' · '+(data.indexed?'clip '+id+' · ':'')+clock(start/rate)+' – '+clock(end/rate)
    b.style.left=start/rate/length*100+'%';b.style.width=(end-start)/rate/length*100+'%'
    wave(el(b,'canvas'),f,start,end)
   })
  })
  function viewport(z,anchor,delta){
   z=clamp(z,1,32)
   pan=clamp(pan+anchor/zoom-anchor/z+delta/zoom,0,1-1/z);zoom=z
   for(let i=0;i<=10;i++)ruler.children[i].textContent=clock(length*(pan+i/(10*z)))
   if(ruler.children[11]){
    const m=ruler.children[11],lo=clamp((a/rate/length-pan)*z,0,1),hi=clamp((b/rate/length-pan)*z,0,1)
    m.style.left=lo*100+'%';m.style.width=(hi-lo)*100+'%'
   }
   const scale=length*rate
   for(const r of regions){
    const from=Math.max(r.start,Math.floor(pan*scale)),to=Math.min(r.end,Math.ceil((pan+1/z)*scale))
    const b=r.button;b.hidden=from>=to
    if(!b.hidden){b.style.left=Math.max(0,(from/scale-pan)*z*100)+'%';b.style.width=(to-from)/scale*z*100+'%';wave(b.children[0],r.f,from,to)}
   }
   minus.disabled=z===1;plus.disabled=z===32;position()
  }
  ruler.onwheel=lanes.onwheel=e=>{
   if(!e.ctrlKey&&!e.metaKey&&!e.shiftKey&&Math.abs(e.deltaY)>Math.abs(e.deltaX))return
   e.preventDefault()
   const box=ruler.getBoundingClientRect()
   if(e.ctrlKey||e.metaKey)viewport(zoom*Math.exp(-e.deltaY*.015),clamp((e.clientX-box.left)/box.width,0,1),0)
   else viewport(zoom,0,(e.deltaX||e.deltaY)/box.width)
  }
  if(zoom!==1)viewport(zoom,0,0)
  selection();mix()
 }
 async function cloudBackup(){
  if(working||mock||page!=='library'||!data.mounted)return
  const id=epoch
  working=true;stop();note('copying and verifying library…')
  let message
  try{
   const changes=await call('cloudBackup',{mounted:data.mounted})
   message=changes.some(c=>c.startsWith('conflict'))?'both copies kept · see qennel / library versions':'library verified in icloud drive'
  }catch(e){message=e.message}
  finally{working=false}
  if(page)await scan()
  if(id+1===epoch)note(message)
 }
 function drawCloud(p,head){
  if(mock)el(head,'span','demo · temporary library')
  else{
   button(head,'show in finder ↗',()=>call('reveal').catch(e=>note(e.message)),'dmPush')
   if(data.warning)el(p,'div',data.warning,'cloudChanges')
  }
  if(data.rows)library(p)
  const notice=el(p,'p','','dmNote');notice.id='dmNotice';notice.setAttribute('role','status')
 }
 function draw(){
  closeLibraryDig?.(false)
  if(!page)return
  const p=$(page);p._updateSources=null;p.replaceChildren();p._move=null;p._select=null;p._layout=null;p._lights=null
  const head=el(p,'div','','dmBar');const title=el(head,'h1',page);if(page==='library')return drawCloud(p,head)
  window.sectionTitle?.(title,page)
  el(head,'span',data.local?(data.projectName||'project').slice(0,22)+' · read only':mock?'demo · tape read only':data.rows?'op-1 / disk · tape read only':'offline')
  if(data.rows)tape(p)

  button(head,'sessions',sessionPanel)
  if(!mock){
   button(head,data.local?'device':'refresh',()=>scan(true))
   if(data.rows&&!data.local)button(head,'eject ↗',()=>action('eject'))
  }
  if(!data.rows){
   const box=el(p,'div','','dmWelcome')
   el(box,'h2','connect in disk mode')
   el(box,'p','listen to the four tracks of your active tape. load library.knl before entering disk mode to browse clips, loops, recordings and files.')
   if(!inventory||offline)button(box,'try demo',()=>$('demo').click(),'black')
  }else{
   library(p)
   position()
  }
  const notice=el(p,'p','','dmNote')
  notice.id='dmNotice';notice.setAttribute('role','status')
  if(data.skipped)note(data.skipped+' files skipped')
  if(data.rows&&!mock&&!data.local)head.title='eject before leaving disk mode'
 }
 const tapeLabel=()=>data.indexed?data.clips.length+' clips':'raw tracks'
 // One native request in flight. Rotate lanes so a long first take cannot
 // hold up the other tracks. A tab change or refresh retires this scan.
 async function loadTape(id,force){
  const queue=tracks().map((f,i)=>({f,i})),progress=queue.map(()=>0)
  let failed=false
  while(queue.length&&page&&!mock&&id===epoch){
   if(working||playing){await new Promise(r=>setTimeout(r,150));continue}
   const item=queue.shift(),{f,i}=item
   try{
    const packet=await call('peaks',{id:f.id,force})
    if(id!==epoch||mock||!page)return
    const raw=atob(packet.peaks),bins=binsFor(f)
    for(let j=0;j<raw.length;j+=2)bins[packet.bin+j/2]=(raw.charCodeAt(j)+256*raw.charCodeAt(j+1))/32767
    const lo=packet.bin*256,hi=lo+raw.length*128
    for(const c of $(page).querySelectorAll('canvas')){
     if(!c._wave)continue
     const [file,start,end]=c._wave,at=file.source?file.start:0
     if((file.source||file)===f&&start+at<hi&&end+at>lo)wave(c,...c._wave)
    }
    progress[i]=packet.done?1:packet.progress
    if(!packet.done)queue.push(item)
   }catch(e){
    if(id!==epoch||mock||!page)return
    failed=true
    note('track '+(i+1)+' · '+e.message+' · refresh to retry')
   }
   const percent=Math.floor(100*progress.reduce((a,b)=>a+b,0)/progress.length)
   $('tapeWaveStatus').textContent=queue.length?'wave '+percent+'%':failed?'partial':tapeLabel()
  }
 }
 async function scan(force=false,session=''){
  if(working||!page)return
  const id=++epoch
  zoom=1;pan=0;filterMode=''
  stop();chosen=null;clip=-1;offset=0;if(!mock)peakCache.clear();deckNow=page==='library'?'library':'tape';saved={tape:0,library:0}
  note('reading disk…')
  try{
   const result=mock?(session?window.demoProject(session):(demo??=simulation())):session?await call('openSession',{session}):await call('scan')
   if(id!==epoch)return
   data=result;if(data.folders&&!data.folders.includes(group)&&!(group==='digs'&&page==='library'&&!mock))group='';draw()
   if(page!=='library'&&!mock&&data.rows)void loadTape(id,force)
  }catch(e){if(id===epoch){data={};draw();note(e.message)}}
 }
 async function action(kind,params={}){
  if(working||!page)return
  const id=epoch
  stop()
  if(kind==='rename'&&!valid(params.name,['clips','loops'].includes(chosen.group)?14:42))return note('use a short name with letters, digits, spaces, dots, underscores or hyphens.')
  const inline=kind==='rename'&&page==='library'
  const original=inline?chosen:null,old=inline?tagKey(original):'',wasDemo=mock
  const renamed=inline?original.path.slice(0,original.path.lastIndexOf('/')+1)+params.name+original.name.slice(original.name.lastIndexOf('.')):''
  if(!inline&&['rename','delete','eject'].includes(kind)){
   if(!await confirmAction(kind==='eject'?'eject op-1?':kind+' '+chosen.name+'?',kind==='eject'?'wait for ejection before leaving disk mode.':(kind==='rename'?'new name · '+params.name+'\n':'')+(mock?'simulation only':page==='library'?'also applies to the op-1 in disk mode · original backed up in music/qennel':'a verified copy will be kept in music/qennel. eject to apply changes.'))||id!==epoch)return
  }
  working=true;note('working…')
  let result=true
  try{
   if(mock){
    if(kind==='delete')data.rows=data.rows.filter(f=>f!==chosen)
    if(kind==='rename'){
     const name=params.name+'.'+chosen.name.split('.').pop()
     if(data.rows.some(f=>folderOf(f)===folderOf(chosen)&&f.name.toLowerCase()===name.toLowerCase()))throw Error('name already taken')
     chosen.name=name;chosen.path=renamed||folderOf(chosen)+'/'+name
    }
   }else {result=await call(kind,params);if(page==='library'&&['delete','rename'].includes(kind))window.requestMirror?.()}
  }catch(e){note(e.message);return}finally{working=false}
  if(!page||!result){note('cancelled');return}
  let warning=''
  if(inline){
   if(id===epoch)lastPath=renamed
   if(meta[old]){
    const key=(wasDemo?'demo/':'')+renamed
    meta[key]=meta[old];delete meta[old]
    if(!wasDemo)try{await bridge({catalogue:JSON.stringify(meta)})}catch(e){warning=' · could not save tags'}
   }
  }
  if(['delete','rename','eject'].includes(kind)||id!==epoch)await scan()
  if(inline)return note('renamed'+warning)
  note((mock?'demo · ':'')+({backup:'tape backed up',export:'original exported',clip:'clip exported',delete:'deleted',rename:'renamed',import:'added to files',eject:'ejected · leave disk mode on your op-1'})[kind]+(!mock&&page!=='library'&&['rename','delete','import'].includes(kind)?' · eject before leaving disk mode':''))
 }
 if(window.webkit)bridge({catalogue:'read'}).then(raw=>{meta=JSON.parse(raw.value)}).catch(()=>{})
 window.projectTape=()=>demo??=simulation()
 window.projectSignal=(f,clips,n)=>signal({...f,demoClips:clips},0,n)
 let pendingProject=''
 window.openProject=id=>{
  if(working)throw Error('audio operation in progress')
  pendingProject=id;tab('audio')
 }
 window.reloadMirroredLibrary=()=>{if(!mock&&page==='library'&&!working&&!playing)scan()}
 window.diskWorkInProgress=()=>working||!!window.soundBatchBusy
 window.diskActive=()=>page
 window.diskTab=id=>{
  closeLibraryDig?.(false)
  ++epoch;++waveID;stop()
  if(page){$(page)._updateSources=null;$(page)._layout=null;$(page)._lights=null;$(page).replaceChildren()}
  if(group==='digs'&&id!=='library')group=''
  page=id==='audio'||id==='library'?id:''
  if(data.local)peakCache.clear()
  data={};offset=0;chosen=null;clip=-1;muted.clear();solo=-1;filter=''
  if(!mock){demo=null;peakCache.clear()}
  if(page){
   const project=pendingProject;pendingProject=''
   if(project){peakCache.clear();group='';solo=-1;muted.clear()}
   draw();if(!working)scan(false,project)
  }
 }
 let polling=false
 setInterval(async()=>{
  if(!page||mock||data.local||working||polling||playing)return
  polling=true
  const id=epoch
  try{const r=await call('poll');if(id===epoch&&r.mounted!==data.mounted)await scan()}catch{}finally{polling=false}
 },2200)
 window.addEventListener('keydown',e=>{
  if(closeLibraryDig){if(e.key==='Escape')closeLibraryDig();return}
  if(!page||working||!data.rows||document.querySelector('dialog[open]')||e.target.closest('input,textarea,select')||e.metaKey||e.altKey||e.ctrlKey)return
  if(page==='library'&&(e.key==='Enter'||e.key==='F2')&&!e.target.closest('button,a')){e.preventDefault();if(!e.repeat)$(page)._rename?.();return}
  if(e.code==='Space'){e.preventDefault();if(!e.repeat)play()}
  if(['ArrowUp','ArrowDown'].includes(e.key)){e.preventDefault();$(page)._move?.(e.key==='ArrowUp'?-1:1)}
 })
})()

;(()=>{
 if(!window.webkit||!$('studioPanel'))return
 window.beforeDiskFlash=async()=>{
  requireThat(!mock,'leave demo first')
  if(!await confirmAction('back up before flashing','switch the original op-1 to disk mode. once mounted, confirm to copy and verify visible files on your mac, then eject. keep it connected.'))return
  msg('checking disk and backing up…')
  await bridge({diskMedia:'scan'})
  const session=await bridge({diskMedia:'snapshot',name:'before firmware'})
  await bridge({diskMedia:'eject'})
  if(await confirmAction('backup verified · '+session.count+' files','leave disk mode and return to usb midi on the same op-1. confirm once connected to review the flash.'))return session.id
 }
 const result=s=>$('studioStatus').textContent=s
 let building=false
 const wrap=fn=>async()=>{
  if(building||busy||sent||window.fwLocked)return
  building=true
  try{await fn()}catch(e){result(e.message)}finally{building=false}
 }
 const setup=async studio=>{
  const name=await bridge({studio})
  $('studioName').textContent=displayLabel(name)
  $('studioBuild').disabled=!name
 }
 setup('read').catch(e=>result(e.message))
 $('studioSetup').onclick=wrap(()=>setup('setup').finally(()=>window.refreshBuildPermission?.()))
 $('studioBuild').onclick=wrap(async()=>{
  requireThat(!plugin&&!selected.size,'clear the current selection and queue first')
  result('compiling in a temporary folder…')
  const f=await bridge({studio:'build'})
  requireThat(f?.data&&!plugin&&!selected.size,'check source and queue, then try again')
  result('build complete · review in plugins')
  if(await queueFinderPlugin(f.name,f.data)){
   if(inventory&&!offline&&!mock&&plugin?.length===1&&!selected.size)send.click()
  }
 })
 $('studioRam').onclick=wrap(async()=>{
  const builds=(await bridge({studio:'pair'})).map(f=>{
   const b=Uint8Array.from(atob(f.data),c=>c.charCodeAt(0)),p=describePlugin(f.name,b)
   const key=b.length+'-'+p.digest,ram=memoryIndex[key]
   requireThat(ram,'missing ram metadata')
   return {ram,text:f.name+' · '+ram.toLocaleString()+' bytes ('+poolIndex[key]+')'}
  })
  const delta=builds[1].ram-builds[0].ram
  result('estimated static ram · '+builds.map(b=>b.text).join(' → ')+' · '+(delta>0?'+':'')+delta.toLocaleString()+' bytes')
 })
 $('studioShot').onchange=()=>result($('studioShot').checked?'show the plugin on your op-1 before opening its inspector. current screen saved to music/qennel/captures.':'capture off')
 window.pluginShot=r=>{
  if(!$('studioShot').checked||busy||sent||offline||mock||liveOn||window.fwLocked||!loadedCapture(inventory)||stateOf(r)!=='loaded')return
  run(async()=>{
   msg('capturing the current op-1 screen…')
   await bridge({studio:'shot',name:r[1],png:await captureScreen()})
   msg('saved in music/qennel/captures')
  })
 }
})()

;(()=>{
 if(!window.webkit?.messageHandlers?.midi||!document.querySelectorAll)return
 const disk=(diskMedia,args={})=>bridge({diskMedia,cloud:true,...args})
 let mount='',state='',detail='',active=false,dirty=false,first=true,timer
 const restore=$('restoreMissing')
 let missing=[]
 function paint(){
  const before=window.mirrorMatches
  if(!mount||state==='busy'||dirty){window.mirrorMatches=null;missing=[]}
  const working=!!(mount&&(state==='busy'||dirty||window.diskWorkInProgress?.()))
  const changed=window.opDiskMounted!==mount||window.opDiskBusy!==working||before!==window.mirrorMatches
  window.opDiskMounted=mount
  window.opDiskBusy=working
  window.mirrorDetail=detail
  window.diskCompareHint=!mount?'connect in disk mode to compare files':working?'comparing files…':detail||'comparison unavailable'
  restore.hidden=mock||!mount||!missing.length
  restore.disabled=working||busy||!!sent||!!window.opDiskEjecting
  restore.textContent='restore missing json ('+missing.length+')'
  renderConnection()
  if(changed){
   try{
    window.redrawSamples?.()
    if(window.diskActive?.()==='library')$('library')._updateSources?.()
   }catch(e){msg('refresh view · '+e.message,true)}
  }
 }
 restore.onclick=async()=>{
  if(!missing.length||active||dirty||mock||!mount||busy||sent||window.fwLocked||window.diskWorkInProgress?.())return
  const batch=missing.slice(),mounted=mount
  active=true
  try{
   if(!await confirmAction('restore '+batch.length+' missing presets?',batch.map(r=>r.path).join('\n')+'\n\ncopy from icloud to the op-1 disk · existing files will not be replaced.'))return
   if(mock||busy||sent||dirty||mounted!==mount)throw Error('disk changed · refresh')
   state='busy';paint()
   await disk('restoreMissing',{mounted,ids:batch.map(r=>r.id)})
   msg(batch.length+' presets restored · verifying disk')
  }catch(e){msg(e.message,true)}
  finally{active=false;if(state==='busy')window.requestMirror()}
 }
 window.ejectOpDisk=async()=>{
  if(!mount||mock||busy||sent||window.fwLocked||window.opDiskEjecting||dirty||state==='busy'||window.diskWorkInProgress?.())return
  if(active){ejectRequested=true;return}
  active=true;window.opDiskEjecting=true;paint()
  try{
   const extras=await disk('synthMetadata',{mounted:mount})
   for(const [path,hash] of Object.entries(extras)){
    if(await confirmAction('archive and remove mac metadata?',path+'\n\nthe matching synth preset stays on your op-1. cancel to keep the metadata and eject.'))
     await disk('synthMetadata',{mounted:mount,path,hash})
   }
   await disk('ejectOriginal',{mounted:mount})
   state=detail=mount=''
   diskPresets=null
   window.stopSound?.()
   msg('op-1 ejected · you can leave disk mode')
  }catch(e){msg(e.message||'could not eject · try again',true)}
  finally{active=window.opDiskEjecting=false;paint()}
 }
 let ejectRequested=false
 async function check(){
  if(mock||active||busy||sent||window.fwLocked||window.diskWorkInProgress?.())return
  active=true
  try{
   const {mounted}=await disk('poll')
   if(mounted!==mount)ejectRequested=false
   if(mock)return
   if(!mounted){mount='';state=dirty?'pending':'';detail='';first=false;return}
   if(mounted===mount&&!dirty)return
   mount=mounted;state='busy';detail='comparing files · leave the op-1 connected';paint()
   const initial=first&&!dirty
   dirty=false;first=false
   const report=await disk('autoFiles',{mounted,initial,inventory:true})
   const rows=report.changes||report
   missing=rows.filter(x=>x.way==='missing')
   window.mirrorKitMetadata=new Set(rows.filter(x=>x.way==='metadata').map(x=>x.path.normalize('NFC').toLowerCase()))
   window.mirrorMatches=new Set(report.matched||[])
   window.mirrorConflicts=new Set(rows.filter(x=>x.way==='conflict').map(x=>x.path.normalize('NFC').toLowerCase()))
   const conflicts=rows.filter(x=>x.way==='conflict'),pending=rows.filter(x=>x.way==='pending')
   state=conflicts.length?'warning':pending.length?'pending':'disk'
   detail=conflicts.length?'both versions kept · '+conflicts.map(x=>x.path).join(', '):pending.length?'next disk connection · '+pending.map(x=>x.path).join(', '):rows.length+' changes verified · eject before unplugging'
   if(missing.length)detail=missing.length+' json presets missing from disk · restore in presets'
   if(!mock){
    if(conflicts.length)msg(detail,true)
    await window.refreshCloudAudio?.()
    if(rows.some(x=>x.way==='cloud'&&x.path.startsWith('library/')))window.reloadMirroredLibrary?.()
   }
  }catch(e){state='warning';detail=e.message||String(e);if(!mock)msg(detail,true)}
  finally{active=false;paint();if(ejectRequested){ejectRequested=false;await window.ejectOpDisk()}}
 }
 window.requestMirror=()=>{if(!mock){dirty=true;paint();clearTimeout(timer);timer=setTimeout(check,350)}}
 setInterval(check,3000)
 setTimeout(check,800)
})()
