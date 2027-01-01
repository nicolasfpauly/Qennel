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
 let serial=0,visit=0,selection=0,active=false,context,player,playToken=0,playingButton,selectedId='',lastMode=false,saving=false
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
 function strip(host,info){
  host.replaceChildren()
  if(!info.indexed){add(host,'small','no tape index');return}
  for(let i=0;i<4;i++){
   const lane=add(host,'div','','prLane')
   for(const [,ch,from,to] of info.clips){
    if(ch!==i||!info.frames)continue
    const cut=add(lane,'i')
    cut.style.left=from/info.frames*100+'%';cut.style.width=(to-from)/info.frames*100+'%'
   }
  }
 }
 function stop(){
  ++playToken
  if(player){player.onended=null;player.stop();player.disconnect();player=null}
  if(playingButton){playingButton.textContent='▷ preview';playingButton=null}
 }
 async function listen(r,b,status){
  const same=playingButton===b;stop();if(same)return
  const token=playToken,demo=mock
  playingButton=b;b.textContent='■ stop';status.textContent=demo?'demo · four tracks':'verifying audio…'
  try{
   context??=new AudioContext();await context.resume()
   if(token!==playToken)return
   let a
   if(demo){
    const t=window.demoProject(r.id)
    a=new Float32Array(12*44100)
    for(const f of t.rows.slice(0,4)){
     const samples=window.projectSignal(f,t.clips,a.length)
     for(let i=0;i<a.length;i++)a[i]+=samples[i]*.42
    }
   }else{
    const data=await call('projectPreview',r.id)
    if(token!==playToken)return
    const raw=Uint8Array.from(atob(data.pcm),x=>x.charCodeAt(0))
    a=Float32Array.from(new Int16Array(raw.buffer),v=>v/32768)
   }
   const buf=context.createBuffer(1,a.length,44100);buf.copyToChannel(a,0)
   player=context.createBufferSource();player.buffer=buf;player.connect(context.destination)
   player.onended=()=>{if(token===playToken){stop();status.textContent='preview complete'}}
   status.textContent='four-track mix · '+(a.length/44100).toFixed(1)+' s';player.start()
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
  stop();const turn=++visit;selection++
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
  const split=add(pane,'div','','prSplit'),list=add(split,'div','','prList'),side=add(split,'div','','prSide')
  const buttons=[]
  async function inspect(versions,r){
   stop();const ticket=++selection;selectedId=r.id
   for(const {btn,items} of buttons)btn.classList.toggle('current',items===versions)
   side.replaceChildren()
   const top=add(side,'div','','prTop')
   add(top,'h2',r.name)
   const picker=add(top,'select','','prPush');picker.setAttribute('aria-label','version history')
   versions.forEach((v,i)=>{const o=add(picker,'option','v'+(versions.length-i)+' · '+date(v));o.value=v.id;o.selected=v.id===r.id})
   picker.onchange=()=>inspect(versions,versions.find(v=>v.id===picker.value))
   const art=add(side,'div','','prTape')
   const actions=add(side,'div','','prTop')
   const status=add(side,'p','','prNote')
   button(actions,'▷ preview',e=>listen(r,e.currentTarget,status),'plain')
   button(actions,'open in audio',()=>{try{window.openProject(r.id)}catch(e){status.textContent=e.message}},'black prPush')
   function field(label,value){const row=add(side,'div','','prField');add(row,'span',label);add(row,'span',value)}
   try{
    const info=await summary(r);if(ticket!==selection)return
    strip(art,info)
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
    const bottom=add(side,'div','','prTop')
    button(bottom,'save new version',()=>saveDialog(versions[0]))
    if(!mock)button(bottom,'restore to mac ↗',async e=>{
     const btn=e.currentTarget;stop();btn.disabled=true
     try{
      if(!await confirmAction('restore '+r.name+'?','verify and copy this version into a new folder in music/qennel. your op-1 stays unchanged.'))return
      status.textContent='verifying…';await call('restoreMac',r.id);status.textContent='restored on mac'
     }catch(err){status.textContent=err.message}finally{btn.disabled=false}
    },'prPush')
   }catch(e){if(ticket===selection)status.textContent=e.message}
  }
  for(const items of groups){
   const r=items[0],btn=button(list,'',()=>inspect(items,items[0]),'prEntry')
   const thumb=add(btn,'span','','prTape'),label=add(btn,'span')
   add(label,'strong',r.name);add(label,'small',date(r)+' · v'+items.length)
   const meta=add(btn,'span','','prTime')
   buttons.push({btn,items,thumb,meta})
  }
  search.oninput=()=>{
   const q=search.value.trim().toLowerCase()
   for(const {btn,items} of buttons)btn.hidden=!items.some(x=>x.name.toLowerCase().includes(q))
   const found=buttons.find(x=>!x.btn.hidden)
   side.hidden=!found
   if(!found){stop();message.textContent='no matching projects';return}
   message.textContent=mock?'demo · temporary projects':'local archive · original tape stays read only'
   if(!buttons.some(x=>!x.btn.hidden&&x.btn.classList.contains('current')))inspect(found.items,found.items[0])
  }
  const group=groups.find(a=>a.some(x=>x.id===selectedId))||groups[0]
  await inspect(group,group.find(x=>x.id===selectedId)||group[0])
  for(const {items,thumb,meta} of buttons){
   if(turn!==visit)return
   try{
    const info=await summary(items[0]);strip(thumb,info)
    add(meta,'span',info.indexed?clock(info.frames/info.rate):'—')
    add(meta,'small',items[0].bpm?items[0].bpm+' bpm':'—')
   }catch{meta.textContent='unavailable'}
  }
 }
})()
