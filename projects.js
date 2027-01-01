;(()=>{
 const pane=$('projects')
 if(!pane)return
 const add=(p,t,text='',cls='')=>{const x=node(t,text,cls);p.append(x);return x}
 const button=(p,text,fn,c='')=>{const b=add(p,'button',text,c);b.onclick=fn;return b}
 const date=r=>new Date(r.date).toLocaleString('en-GB',{day:'numeric',month:'short',year:'numeric',hour:'2-digit',minute:'2-digit'}).toLowerCase()
 const clock=seconds=>Math.floor(seconds/60)+':'+String(Math.floor(seconds%60)).padStart(2,'0')
 const key=r=>r.project||r.id
 function grouped(rows){
  const all=new Map()
  const time=r=>r.created*1000||Date.parse(r.date)||0
  for(const row of [...rows].sort((a,b)=>time(b)-time(a))){
   if(!all.has(key(row)))all.set(key(row),[])
   all.get(key(row)).push(row)
  }
  return [...all.values()]
 }
 const demoRows=[],sources=new Map(),details=new Map()
 let serial=0,visit=0,active=false,context,player,playToken=0,playingButton,selectedId='',lastMode=false,saving=false
 function demoSave(name,bpm,source,parent='',days=0){
  const id='demo-'+(++serial),created=Date.now()/1000-days*86400
  const copy={...source,projectName:name,local:id,rows:source.rows.map(r=>({...r})),clips:source.clips.map(c=>c.slice()),folders:[...source.folders]}
  sources.set(id,copy)
  const row={id,project:parent||id,name,bpm,created,date:new Date(created*1000).toISOString(),count:copy.rows.length+5,bytes:copy.rows.reduce((s,f)=>s+f.bytes,0)}
  demoRows.unshift(row);return row
 }
 function seed(){
  if(demoRows.length)return
  const tape=window.projectTape()
  const variant=n=>({...tape,clips:tape.clips.filter((c,i)=>(i+n)%4!==1&&c[3]<=(n===1?37:60)*44100)})
  const a=demoSave('barbican',128,variant(1),'',6)
  demoSave('barbican',128,tape,a.id,1)
  demoSave('glass',95,variant(1),'',3)
  demoSave('late shift',112,variant(2),'',5)
 }
 window.demoProject=id=>{const source=sources.get(id);if(!source)throw Error('demo project unavailable');return source}
 const call=(diskMedia,session='',extra={})=>mock?Promise.reject(Error('demo only')):bridge({diskMedia,session,...extra})
 async function summary(r){
  if(details.has(r.id))return details.get(r.id)
  let info
  if(mock){
   const {clips,rows}=window.demoProject(r.id)
   info={clips,rate:44100,frames:Math.max(0,...clips.map(c=>c[3])),indexed:true,library:rows.length-4,plugins:['plugins/clipeditor.knl','plugins/library.knl','plugins/qatsi.knl'],presets:8}
  }else info=await call('projectDetails',r.id)
  details.set(r.id,info);return info
 }
 function strip(host,info,mix){
  host.replaceChildren()
  if(!info.indexed){add(host,'small','no tape index');return}
  const solo=new Set(),mute=new Set(),rows=[],cuts=[]
  function update(){
   rows.forEach(({row,m,s},i)=>{
    const audible=!mute.has(i)&&(!solo.size||solo.has(i))
    m.setAttribute('aria-pressed',String(mute.has(i)));s.setAttribute('aria-pressed',String(solo.has(i)))
    row.classList.toggle('quiet',!audible)
    const gain=mix.gains[i]
    if(gain)gain.gain.setTargetAtTime(audible ? .25 : 0,context.currentTime,.006)
   })
  }
  mix.update=update
  for(let i=0;i<4;i++){
   const row=add(host,'div','','prTrack')
   add(row,'span','0'+(i+1))
   function toggle(label,set,name){
    const b=button(row,label,()=>{set.has(i)?set.delete(i):set.add(i);update()})
    b.setAttribute('aria-label',name+' track '+(i+1));return b
   }
   rows.push({row,m:toggle('m',mute,'mute'),s:toggle('s',solo,'solo')})
   const lane=add(row,'div','','prLane')
   for(const [,ch,from,to] of info.clips){
    if(ch!==i||!info.frames)continue
    const cut=add(lane,'i')
    cut.style.left=from/info.frames*100+'%';cut.style.width=(to-from)/info.frames*100+'%'
    cuts.push({cut,from,to})
   }
  }
  const cursor=add(host,'div','','prCursor');cursor.hidden=true
  mix.draw=frame=>{
   cursor.hidden=frame<0||!info.frames||frame>info.frames
   if(!cursor.hidden)cursor.style.left=(100*frame/info.frames)+'%'
   for(const {cut,from,to} of cuts)cut.classList.toggle('playing',frame>=from&&frame<to)
  }
  update()
 }
 function stop(){
  ++playToken
  if(player){
   for(const src of player.sources){src.onended=null;src.stop();src.disconnect()}
   for(const gain of player.gains)gain.disconnect()
   player.gains=[];player.draw?.(-1);player=null
  }
  if(playingButton){playingButton.textContent='▷ preview';playingButton=null}
 }
 async function listen(r,b,status,mix){
  const same=playingButton===b;stop();if(same)return
  const token=playToken,demo=mock
  playingButton=b;b.textContent='■ stop';status.textContent=demo?'demo · four tracks':'verifying audio…'
  try{
   context??=new AudioContext();await context.resume()
   if(token!==playToken)return
   let count=12*44100,start=0,channels
   if(demo){
    const t=window.demoProject(r.id)
    channels=t.rows.slice(0,4).map(f=>window.projectSignal(f,t.clips,count))
   }else{
    const data=await call('projectPreview',r.id,{separate:true})
    if(token!==playToken)return
    count=data.count;start=data.start
    channels=data.channels.map(pcm=>Float32Array.from(new Int16Array(Uint8Array.from(atob(pcm),x=>x.charCodeAt(0)).buffer),v=>v/32768))
   }
   player=mix;mix.sources=[]
   for(const samples of channels){
    const buf=context.createBuffer(1,count,44100);buf.copyToChannel(samples.subarray(0,count),0)
    const src=context.createBufferSource(),gain=context.createGain()
    gain.gain.value=.25;src.buffer=buf;src.connect(gain);gain.connect(context.destination)
    mix.sources.push(src);mix.gains.push(gain)
   }
   mix.update?.()
   mix.sources[0].onended=()=>{if(token===playToken){stop();status.textContent='preview complete'}}
   const at=context.currentTime+.04
   for(const src of mix.sources)src.start(at)
   function tick(){
    if(token!==playToken)return
    mix.draw?.(start+Math.max(0,context.currentTime-at)*44100)
    requestAnimationFrame(tick)
   }
   status.textContent='preview · '+(count/44100).toFixed(1)+' s';tick()
  }catch(e){if(token===playToken){stop();status.textContent=e.message}}
 }
 function saveDialog(previous){
  if(saving)return
  stop()
  const d=add(document.body,'dialog','','companion prDialog')
  add(d,'h2',previous?'save version':'new project')
  add(d,'p',mock?'demo · temporary copy of the demo tape only':'connect your original op-1 in disk mode. all visible files will be copied to your mac and verified. keep the cable connected until complete.')
  const bar=add(d,'div','','cpBar'),name=add(bar,'input'),tempo=add(bar,'input')
  name.value=previous?.name||'';name.maxLength=60;name.placeholder='project name';name.setAttribute('aria-label','project name')
  tempo.type='number';tempo.min=20;tempo.max=300;tempo.placeholder='bpm · optional';tempo.value=previous?.bpm||'';tempo.setAttribute('aria-label','beats per minute')
  const status=add(d,'p','tape · library · presets · visible plugins')
  const cancel=button(bar,'cancel',()=>d.close(),'cpEnd')
  const save=button(bar,'save',async()=>{
   if(saving)return
   const text=name.value.trim().toLowerCase(),bpm=Number(tempo.value)
   if(!text||!tempo.validity.valid||!Number.isInteger(bpm)){status.textContent='enter a name and optionally a tempo from 20 to 300';return}
   saving=true;save.disabled=cancel.disabled=true
   try{
    let row
    if(mock)row=demoSave(text,bpm,window.projectTape(),previous?key(previous):'')
    else{
     const {mounted}=await call('poll')
     if(!mounted)throw Error('no original op-1 detected · enter disk mode and retry')
     status.textContent='copying and verifying… keep your op-1 connected'
     row=await call('projectSave',previous?.id||'',{name:text,bpm,mounted})
    }
    selectedId=row.id;d.close()
    window.projectsTab('projects',mock?'saved in demo':'verified · '+row.count+' files · '+memorySize(row.reused||0)+' reused on mac')
   }catch(e){status.textContent=e.message}finally{saving=false;save.disabled=cancel.disabled=false}
  },'black')
  d.oncancel=e=>{if(saving)e.preventDefault()};d.onclose=()=>d.remove();d.showModal();name.focus()
 }
 window.projectsTab=async(id,feedback='')=>{
  stop();const turn=++visit
  active=id==='projects';if(!active)return
  if(lastMode!==mock){selectedId='';lastMode=mock}
  pane.replaceChildren()
  const head=add(pane,'div','','prTop')
  window.sectionTitle(add(head,'h1','projects'),'projects');const count=add(head,'small')
  const search=add(head,'input','','prPush');search.type='search';search.placeholder='search projects';search.setAttribute('aria-label','search projects')
  button(head,'refresh',()=>window.projectsTab('projects'))
  button(head,'+ new project',()=>saveDialog(null),'black')
  const message=add(pane,'p',feedback||(mock?'demo · changes last until you quit':'local archive · original tape stays read only'),'prNote')
  let groups
  try{if(mock)seed();groups=grouped(mock?demoRows:await call('sessions'))}
  catch(e){message.textContent=e.message;return}
  if(turn!==visit)return
  count.textContent=groups.length
  if(!groups.length){
   const empty=add(pane,'div','','prEmpty');add(empty,'h2','save your first tape')
   add(empty,'p','connect in disk mode, then choose + new project. open it later with your op-1 unplugged.')
   if(!mock&&(!inventory||offline))button(empty,'try demo',()=>$('demo').click())
   return
  }
  const list=add(pane,'div','','prList'),buttons=[]
  function select(entry){
   if(selectedId!==entry.r.id)stop()
   selectedId=entry.r.id
   for(const x of buttons){
    x.btn.classList.toggle('current',x===entry)
    x.title.setAttribute('aria-pressed',String(x===entry))
    if(x!==entry)x.fold.open=false
   }
  }
  async function render(entry,r){
   const {btn,items:versions}=entry
   entry.r=r;btn.replaceChildren()
   const top=add(btn,'div','','prTop'),mix={gains:[]}
   entry.title=button(top,r.name,()=>select(entry),'prName')
   entry.title.setAttribute('aria-pressed',String(selectedId===r.id))
   const picker=add(top,'select');picker.setAttribute('aria-label','version history')
   versions.forEach((v,i)=>{const o=add(picker,'option','v'+(versions.length-i)+' · '+date(v));o.value=v.id;o.selected=v.id===r.id})
   picker.onchange=()=>{const v=versions.find(v=>v.id===picker.value);stop();selectedId=v.id;const result=render(entry,v);select(entry);return result}
   const meta=add(top,'span','','prTime')
   const status=add(top,'span','','prStatus');status.setAttribute('role','status')
   button(top,'▷ preview',e=>{select(entry);listen(r,e.currentTarget,status,mix)},'prPush')
   button(top,'open in audio',()=>{try{window.openProject(r.id)}catch(e){status.textContent=e.message}},'black')
   const art=add(btn,'div','','prTape')
   const foldout=entry.fold=add(btn,'details','','prInfo')
   add(foldout,'summary','details')
   const side=add(foldout,'div','','prSide')
   const bottom=add(side,'div','','prTop')
   button(bottom,'save new version',()=>saveDialog(versions[0]))
   function field(label,value){const row=add(side,'div','','prField');add(row,'span',label);add(row,'span',value)}
   try{
    const info=await summary(r);if(turn!==visit||entry.r!==r)return
    strip(art,info,mix)
    meta.textContent=(info.indexed?clock(info.frames/info.rate)+' · '+info.clips.length+' clips':'no index')+(r.bpm?' · '+r.bpm+' bpm':'')
    field('tape',info.indexed?clock(info.frames/info.rate)+' · '+info.clips.length+' regions':'no index')
    field('tempo',r.bpm?r.bpm+' bpm':'—')
    field('library',info.library+' files')
    field('presets',info.presets)
    field('archive',memorySize(r.bytes))
    const fold=add(side,'details');add(fold,'summary','plugin files · '+info.plugins.length)
    info.plugins.forEach(x=>add(fold,'div',x))
    if(!mock&&info.plugins.length){
     if(inventory&&!offline)button(fold,'review plugins',()=>window.reviewProjectPlugins(r.id))
     else add(fold,'p','connect in midi mode to compare plugins')
    }
    if(!mock)button(bottom,'restore to mac ↗',async e=>{
     const btn=e.currentTarget;stop();btn.disabled=true
     try{
      if(!await confirmAction('restore '+r.name+'?','verify and copy this version into a new folder in music/qennel. your op-1 stays unchanged.'))return
      status.textContent='verifying…';await call('restoreMac',r.id);status.textContent='restored on mac'
     }catch(err){status.textContent=err.message}finally{btn.disabled=false}
    },'prPush')
   }catch(e){if(entry.r===r)status.textContent=e.message}
  }
  for(const items of groups){
   const btn=add(list,'section','','prEntry'),r=items.find(x=>x.id===selectedId)||items[0]
   const entry={btn,items,r}
   buttons.push(entry)
   btn.onclick=()=>select(entry)
   await render(entry,r)
   if(turn!==visit)return
  }
  search.oninput=()=>{
   const q=search.value.trim().toLowerCase()
   for(const {btn,items} of buttons)btn.hidden=!items.some(x=>x.name.toLowerCase().includes(q))
   const found=buttons.find(x=>!x.btn.hidden)
   list.hidden=!found
   if(!found){stop();message.textContent='no matching projects';return}
   message.textContent=mock?'demo · temporary projects':'local archive · original tape stays read only'
   if(!buttons.some(x=>!x.btn.hidden&&x.btn.classList.contains('current')))select(found)
  }
  select(buttons.find(x=>x.r.id===selectedId)||buttons[0])

 }
})()
