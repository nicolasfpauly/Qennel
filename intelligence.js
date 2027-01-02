// Compare stable numeric versions conservatively. Unknown/beta labels need review.
;(()=>{
 function newer(a,b){
  const parse=v=>/^v?\d+(?:\.\d+){0,3}$/i.test(v)?String(v).replace(/^v/i,'').split('.').map(Number):null
  const x=parse(a),y=parse(b)
  if(!x||!y)return null
  for(let i=0;i<4;i++){const d=(x[i]||0)-(y[i]||0);if(d)return d>0}
  return false
 }
 function snapshot(inv){
  return inv.rows.filter(r=>validName(r[1])&&r[2]!=='builtin'&&r[3].endsWith('.knl')&&r[10]!=='shadowed by earlier provider')
   .map(r=>({name:r[1],version:r[4],on:!inv.off?.includes(r[1]),path:r[3],ram:estimatedLoad(r)}))
 }
 function compare(inv,wanted){
  const existing=snapshot(inv)
  const names=new Set([...existing,...wanted].map(x=>x.name))
  return [...names].sort().map(name=>{
   const matches=inv.rows.filter(r=>r[1]===name&&r[10]!=='shadowed by earlier provider')
   const row=matches[0],now=existing.find(x=>x.name===name),target=wanted.find(x=>x.name===name)
   const conflict=matches.length>1||row&&(!now||row[8]==='failed'||row[8]==='skipped'&&row[10])||target?.path&&inv.rows.some(r=>r[3]===target.path&&r[1]!==name)
   const change=conflict?'conflict':!target?'keep':!now?target.on?'missing':'absent':now.on!==target.on?target.on?'enable':'disable':'keep'
   return {name,now,row,target,change}
  })
 }
 // Oplug release 0.5 bundles the Opus 0.5 and Hundekraft 0.3 ports.
 function knlVersion(p,f){
  return f.sha256==='e3b835fb906f24fc12e032feb9d859d2eef15ee8759bfa648aa4cfadff74a772'&&f.filename==='tape_drive.knl'?'0.3':p.latest_version
 }
 // Oplug release numbers may describe the package, not its Hundekraft port.
 // Seed verified file identities to avoid refetching common bundled KNLs.
 const knownKnls=new Map([
  ['9c00d7c24c1b51ba7719fc8eb32f28396734cc08acd7b04092173a4e7c88ed5d',{name:'amp',size:38264,crc:0x5e453adb}],
  ['497f346e58d9f72cfe73b3b4888c212dca1f8f251d07c4f2bdca3ada2759aa1b',{name:'bitcrusher',size:37408,crc:0x2dc5622c}],
  ['e850d338ab21410698e4e1b7b91a05f224e3da8d110c51b279ed1f9c6f06391d',{name:'ensemble',size:27592,crc:0xb3e9e763}],
  ['1804a8625c42bfb8a265baa72ce3fe55d71310815e3dc52101774c0e4b4ac4e3',{name:'hold',size:13832,crc:0xda9ddbb3}],
  ['b8f8162c169bcf974aafeae156a95e948876df2c60df4e9216dff31ec4cd1147',{name:'vox',size:30128,crc:0x3185ef75}]
 ])
 function sameBuild(x,file){
  const id=knownKnls.get(file?.sha256),row=x.row
  return !!(id&&row&&id.name===x.name&&id.size===file.size&&id.size===Number(row[6])&&
   /^(?:0x)?[0-9a-f]{1,8}$/i.test(row[7])&&parseInt(row[7],16)===id.crc)
 }
 async function verifyCandidates(inv,catalog,skip,fetchFile){
  const pending=compare(inv,[]).filter(x=>!skip.has(x.name)).map(x=>{
   const {match,eligible}=updateFor(x,catalog,{})
   const f=match?.f
   return eligible&&f&&f.size===Number(x.row[6])&&f.sha256&&!knownKnls.has(f.sha256)&&f
  }).filter(Boolean)
  // Fetch only same-size candidates. The native Oplug bridge verifies SHA-256.
  async function worker(){
   while(pending.length){
    const f=pending.pop()
    try{
     const item=await fetchFile(f)
     if(item.path==='plugins/'+f.filename&&item.bytes.length===f.size)
      knownKnls.set(f.sha256,{name:f.filename.slice(0,-4),size:f.size,crc:item.digest})
    }catch{ /* Retain the version-based result when verification is unavailable. */ }
   }
  }
  await Promise.all([worker(),worker()])
 }
 function updateFor(x,catalog,tags){
  const {name,now,change}=x
  const matches=catalog.flatMap(p=>storeChoices(p,'hundekraft').filter(f=>f.filename.toLowerCase()===name.toLowerCase()+'.knl').map(f=>({p,f})))
  const match=matches.length===1?matches[0]:matches.length?'ambiguous':null
  const version=match?.f?knlVersion(match.p,match.f):'',gh=Object.hasOwn(tags,name)?tags[name]:''
  const available=newer(version,now?.version)===true&&!sameBuild(x,match?.f),git=newer(gh,now?.version)===true
  return {match,version,gh,available,git,eligible:change!=='conflict'&&(available||git)}
 }
 if(!window.webkit||!$('plans'))return
 const el=(p,t,text='',c='')=>{const x=node(t,text,c);p.append(x);return x}
 function modal(title){
  const d=el(document.body,'dialog','','companion')
  const top=el(d,'div','','cpBar');el(top,'h2',title)
  const close=el(top,'button','close','cpEnd');close.onclick=()=>d.close()
  d.onclose=()=>d.remove();d.showModal();return d
 }
 const locked=()=>busy||sent||window.fwLocked||$('modal').open
 const safe=(status,fn)=>async e=>{
  try{if(!locked())await fn(e)}catch(err){status.textContent=err.message||String(err)}
 }
 const manager=()=>bridge({companion:'read'}).then(x=>$('allowBuild33').checked=x)
 manager().catch(()=>{})
 window.refreshBuildPermission=manager
 $('allowBuild33').onchange=async e=>{
  const allow=e.target.checked
  try{
   if(allow&&!await confirmAction('allow local mcp builds?','mcp may run this trusted sdk and compiler on the latest local source. outputs stay on this mac. changing the source selection revokes access.'))return
   await bridge({companion:'authorise',allow})
  }catch(e){msg(e.message,true)}finally{await manager()}
 }
 $('inbox33').onclick=async()=>{
  const d=modal('mcp inbox'),note=el(d,'p','local files · review before sending')
  await safe(note,async()=>{
   const {files}=await bridge({companion:'inbox'})
   if(!files.length)note.textContent='no builds or kits yet'
   for(const file of files){
    const line=el(d,'div','','cpBar');el(line,'span',file.name);el(line,'small',file.date.slice(0,16).replace('T',' ')+' utc')
    const b=el(line,'button','add to queue','cpEnd')
    b.onclick=safe(note,async()=>{
     const f=await bridge({companion:'inbox',id:file.id})
     if(!d.open||locked())return
     d.close();await queueFinderPlugin(f.name,f.data)
    })
   }
  })()
 }
 const encoded='/*ignored-updates*/'
 const ignored=new Set(encoded.startsWith('/')?[]:JSON.parse(atob(encoded)))
 const demoIgnored=new Set()
 const exclusions=demo=>demo?demoIgnored:ignored
 let cache,watchKey=''
 function indicator(n){
  const b=$('plans'),label=n?n+' plugin update'+(n===1?'':'s')+' available':'updates'
  b.setAttribute('data-available',n?'yes':'no')
  b.setAttribute('aria-label',label);b.title=label
 }
 function checkKey(inv,demo){
  return JSON.stringify([demo,inv.core,inv.rows.map(r=>[r[1],r[2],r[3],r[4],r[6],r[7],r[8],r[10]])])
 }
 function current(){return listedPlugins()}
 function versions(inv,demo,force=false){
  const key=checkKey(inv,demo)
  if(cache?.key===key&&(!force||cache.pending))return cache.promise
  const entry=cache={key,pending:true}
  entry.promise=(async()=>{
   if(demo){
    const first=snapshot(inv).find(x=>newer('9.0',x.version))
    const catalog=first?[{latest_version:'9.0',releases:[{version:'9.0',withdrawn:false,files:[{format:'knl',firmwares:['hundekraft'],filename:first.name+'.knl'}]}]}]:[]
    return {catalog,tags:{},message:'demo · simulated update · no network or device writes'}
   }
   const [a,b]=await Promise.allSettled([bridge({oplug:'catalog'}),bridge({releaseCheck:snapshot(inv).map(r=>r.name)})])
   const tags=b.value||{},catalog=a.value?JSON.parse(a.value).plugins||[]:[]
   if(catalog.length)await verifyCandidates(inv,catalog,exclusions(demo),async f=>{
    const raw=await bridge({oplug:f.download_url})
    return describePlugin(f.filename,Uint8Array.from(atob(raw),c=>c.charCodeAt(0)))
   })
   const message=(catalog.length?'oplug · '+catalog.length+' entries':'oplug unavailable')+' / '+(b.status==='fulfilled'?'github · '+Object.values(tags).filter(Boolean).length+' releases matched':'github unavailable')
   return {catalog,tags,message}
  })().then(result=>{
   if(cache===entry&&current()&&checkKey(current(),mock)===key){
    indicator(compare(inv,[]).filter(x=>!exclusions(demo).has(x.name)&&updateFor(x,result.catalog,result.tags).eligible).length)
   }
   return result
  }).finally(()=>{entry.pending=false})
  return entry.promise
 }
 window.refreshUpdates=()=>{
  const key=current()?checkKey(current(),mock):''
  if(key===watchKey)return
  watchKey=key;indicator(0)
  if(!key){cache=null;return}
  versions(current(),mock).catch(()=>{})
 }
 $('plans').onclick=()=>openPlans('',true)
 $('profiles').onclick=()=>openPlans()
 window.reviewProjectPlugins=id=>openPlans(id)
 async function saveExclusion(hidden,key,restore,demo){
  const next=new Set(hidden)
  if(restore)next.delete(key);else next.add(key)
  if(!demo)await bridge({ignoredUpdates:[...next].sort()})
  if(restore)hidden.delete(key);else hidden.add(key)
 }
 function offlineExclusions(){
  const d=modal('ignored updates')
  el(d,'p','offline · connect your op-1 to check updates. enter an exact plugin name to ignore it on this mac.')
  const bar=el(d,'div','','cpBar'),name=el(bar,'input')
  name.placeholder='plugin name';name.maxLength=64
  const add=el(bar,'button','ignore updates','black'),rows=el(d,'div','','cpTable'),note=el(d,'p')
  let saving=false
  function draw(){
   rows.replaceChildren()
   for(const key of [...ignored].sort()){
    const row=el(rows,'div','','cpBar')
    el(row,'span',key)
    el(row,'button','restore updates','cpEnd').onclick=safe(note,()=>change(key,true))
   }
   note.textContent=ignored.size+' ignored on this mac'
  }
  async function change(key,restore){
   if(saving)return
   requireThat(key&&validName(key),'enter a valid plugin name')
   saving=true
   try{
    await saveExclusion(ignored,key,restore,false)
    if(!restore)name.value=''
    draw()
    if(inventory&&!offline){watchKey='';cache=null;window.refreshUpdates()}
   }finally{saving=false}
  }
  add.onclick=safe(note,()=>change(name.value.trim().replace(/\.knl$/i,''),false))
  draw()
 }
 async function openPlans(session='',updates=false){
  if(locked())return
  const cached=updates&&(!inventory||offline)
  if(cached?!current():!inventory||offline){
   if(updates)return offlineExclusions()
   msg('connect your op-1 or start demo first');return
  }
  const inv=current(),demo=mock,d=modal(updates?'updates':'plugin profiles')
  if(updates)d.className+=' updatesOnly'
  if(cached)el(d,'p','offline · last seen '+new Date(inv.time).toLocaleString('en-GB')+' · connect your op-1 to install updates')
  const fresh=()=>requireThat(d.open&&inv===current()&&demo===mock&&!locked(),'inventory changed · reopen this window')
  const bar=el(d,'div','','cpBar'),pick=el(bar,'select'),name=el(bar,'input')
  name.placeholder='project or profile name';name.maxLength=48
  const save=el(bar,'button','save profile'),forget=el(bar,'button','forget')
  const hidden=exclusions(demo)
  let showing=false,saving=false
  const toggleIgnored=updates?el(bar,'button','show ignored'):null
  if(updates)toggleIgnored.onclick=()=>{if(!transaction&&!loading&&!saving){showing=!showing;draw()}}
  const reload=el(bar,'button','check updates','cpEnd')
  const info=el(d,'p','checking versions…'),table=el(d,'div','','cpTable')
  const bottom=el(d,'div','','cpBar'),summary=el(bottom,'small')
  const deps=el(bottom,'button','queue missing','cpEnd'),apply=el(bottom,'button','apply profile','black')
  const note=el(d,'p','profiles remember installed knls, versions and enabled states. unlisted plugins stay unchanged.')
  if(updates){
   for(const item of [pick,name,save,forget,deps,apply])item.hidden=true
   note.textContent='only newer versions are shown. review the queue before sending.'
  }
  const updateAll=updates?el(bottom,'button','update all','black cpEnd'):null
  if(updateAll){
   updateAll.disabled=true
   updateAll.onclick=safe(note,()=>{if(!updateAll.disabled) return stage(candidates)})
  }
  const store=value=>bridge({companion:'profiles',demo,value:value??null})
  const edits=new Map()
  let sessions=[],archives=[],profiles=[],catalog=[],tags={},loading=false,transaction=false,report=[],candidates=[],ready=false
  function choices(id=''){
   pick.replaceChildren()
   for(const [key,label] of [['','current setup'],...profiles.map(p=>[p.id,p.name]),...sessions.map(s=>[s.id,'session · '+s.name+' · '+s.date.slice(0,10)])])el(pick,'option',label).value=key
   pick.value=id
  }
  function ignoreButton(row,key,restore){
   const b=el(row,'button',restore?'restore updates':'ignore updates','ignoreUpdate')
   b.setAttribute('aria-label',b.textContent+' · '+key)
   b.onclick=safe(note,async()=>{
    if(transaction||loading||saving)return
    fresh()
    if(!restore&&plugin?.some(item=>item.name===key))throw Error('remove '+key+' from the queue before ignoring it')
    saving=true
    try{
     await saveExclusion(hidden,key,restore,demo)
     if(!hidden.size)showing=false
     if(d.open&&current()===inv&&mock===demo)draw()
    }finally{saving=false}
   })
  }
  function draw(){
   const profile=profiles.find(p=>p.id===pick.value)
   forget.disabled=!profile;save.disabled=!!pick.value||!Array.isArray(inv.off)||!ready
   report=compare(inv,profile?.items||archives.map(a=>({name:a.name,on:true,path:a.path,version:'saved'})))
   table.replaceChildren();candidates=[]
   const addLine=(values,c='')=>{const row=el(table,'div','','cpRow '+c);for(const v of values)el(row,'span',v);return row}
   if(updates){
    toggleIgnored.textContent=showing?'show updates':'show ignored'+(hidden.size?' · '+hidden.size:'')
    toggleIgnored.disabled=!hidden.size
    updateAll.hidden=showing
    addLine(['plugin','installed','oplug','github','',''],'cpHead')
   }
   else addLine(['plugin','installed',pick.value?'profile':'enabled','oplug / github','ram · est.','action'],'cpHead')
   let count=0,conflicts=0
   for(const x of report){
    const {name,now,target,change}=x
    const {match,version,gh,available,git,eligible}=updateFor(x,catalog,tags)
    const excluded=hidden.has(name)&&!!now
    if(updates&&(!eligible||hidden.has(name)))continue
    if(eligible&&!excluded)count++
    if(showing)continue
    if(change==='conflict'||match==='ambiguous')conflicts++
    const saved=archives.find(a=>a.name===name)
    const candidate=saved?change==='missing':match?.f&&change!=='conflict'&&(available||change==='missing')
    if(change==='missing'&&candidate)candidates.push({...x,...match,saved})
    const mem=now?.ram,ram=mem?.bytes?(mem.rough?'~ ':'')+memorySize(mem.bytes):'—'
    const line=updates?addLine([name,now.version,version||'—',gh||'—']):addLine([name,(now?.version||'—')+(now&&!now.on?' · off':''),target?(target.version||'—')+(target.on?'':' · off'):'—',
      (match==='ambiguous'?'multiple':version||'—')+' / '+(gh||'—'),ram,change],change==='conflict'||available||git?'cpFlag':'')
    if(!updates&&!pick.value&&now&&change!=='conflict'&&inv.off){
     const box=el(line.children[2],'input');box.type='checkbox';box.checked=edits.get(name)??now.on
     box.setAttribute('aria-label',name+' enabled in new profile')
     box.onchange=()=>{edits.set(name,box.checked);note.textContent='save this profile to review changes · the device is unchanged'}
    }
    if(x.row?.[10])line.title=x.row[10]
    if(target?.ram?.bytes&&mem?.bytes)line.children[4].title='current minus saved · '+(mem.bytes-target.ram.bytes)+' bytes'
    if(excluded)continue
    if(candidate&&!(updates&&git&&newer(gh,version))){
     if(updates&&!plugin?.some(item=>item.name===name))candidates.push({...x,...match})
     const b=el(line,'button',updates?'queue':change==='missing'?'queue':'update')
     b.disabled=!!cached
     b.onclick=safe(note,()=>stage([{...x,...match,saved}]))
    }else if(git){
     const link=el(line,'a','github ↗')
     link.href='https://github.com/nicolasfpauly/'+(name==='shanti'?'tanpura-shanti':name)+'.knl/releases/latest'
    }
    if(updates)ignoreButton(line,name,false)
   }
   if(updates){
    indicator(count)
    if(showing){
     for(const key of [...hidden].sort()){
      const x=report.find(x=>x.name===key)
      const v=x?updateFor(x,catalog,tags):{}
      ignoreButton(addLine([key,x?.now?.version||'—',v.version||'—',v.gh||'—','']),key,true)
     }
     updateAll.disabled=true;table.hidden=false
     summary.textContent=hidden.size+' ignored'
     note.textContent=demo?'demo only':'ignored on this mac · excluded from update all and notifications'
     return
    }
    summary.textContent=count?count+' update'+(count===1?'':'s')+' available':'no newer versions found in available sources'
    updateAll.disabled=!!cached||!candidates.length
    const manual=count-candidates.length
    note.textContent=cached?'connect your op-1 to refresh versions and queue updates':(manual?candidates.length+' of '+count+' ready · skip queued plugins and github links. ':'')+'review the queue before sending.'
    table.hidden=!count
    return
   }
   const changes=report.filter(x=>['enable','disable'].includes(x.change))
   const missing=report.filter(x=>x.change==='missing')
   summary.textContent=count+' newer · '+conflicts+' conflicts · '+missing.length+' missing · '+changes.length+' changes'
   apply.disabled=!profile||!changes.length||!!missing.length||report.some(x=>x.change==='conflict')||!inv.off
   deps.disabled=!candidates.length
  }
  async function stage(list){
   fresh();if(cached||transaction||saving||loading)return
   if(demo){note.textContent='demo · '+list.map(x=>x.name).join(', ')+' · no downloads';return}
   transaction=true
   if(updateAll)updateAll.disabled=true
   try{
    const before=plugin
    requireThat(!selected.size&&!before?.some(p=>p.overlay)&&(before?.length||0)+list.length<=128,'clear removal selection or pending queue first')
    note.textContent='checking files and sha-256…'
    const batch=[],lines=[],failures=[]
    for(const [index,{name,now,target,p,f,saved,row}] of list.entries()){
     if(updates)requireThat(!hidden.has(name),'updates ignored · '+name)
     if(saved){
      requireThat(![...(before||[]),...batch].some(b=>b.path===saved.path||b.name===name),'already queued · '+name)
      batch.push(saved);lines.push(name+' · verified session copy');continue
     }
     note.textContent='downloading '+(index+1)+' / '+list.length+' · '+name+' · verifying sha-256…'
     try{
      const raw=await bridge({oplug:f.download_url});fresh()
      const item=describePlugin(f.filename,Uint8Array.from(atob(raw),c=>c.charCodeAt(0)))
      const tapeAlias=name==='tape_drive'&&item.name==='tape drive'&&f.filename==='tape_drive.knl'&&item.path==='plugins/tape_drive.knl'
      requireThat((item.name===name||tapeAlias)&&!item.mod,'unexpected plugin identity · '+name)
      if(tapeAlias)item.name=name
      if(now&&row&&item.bytes.length===Number(row[6])&&item.digest===parseInt(row[7],16)){
       knownKnls.set(f.sha256,{name,size:item.bytes.length,crc:item.digest})
       throw Error('already installed')
      }
      requireThat(![...(before||[]),...batch].some(b=>b.path===item.path||b.name===name),'already queued · '+name)
      item.catalogHash=f.sha256;batch.push(item)
      const ram=memoryIndex[item.bytes.length+'-'+item.digest],delta=ram-(now?.ram?.bytes||0)
      lines.push(name+' by '+p.owner+' · '+(now?.version||'missing')+' → '+knlVersion(p,f)+(target?.version?' · profile '+target.version:'')+' · '+(ram?(delta>0?'+':'')+delta+' bytes est.':'ram unknown'))
     }catch(error){
      fresh()
      const reason=error.message||String(error)
      if(!updates||list.length===1)throw Error(name+' · '+reason)
      failures.push(name+' · '+reason)
      if(reason.includes('oplug is busy')){
       if(index+1<list.length)failures.push('not attempted · '+list.slice(index+1).map(x=>x.name).join(', '))
       break
      }
     }
    }
    if(!batch.length)throw Error('nothing queued · '+failures.join(' / '))
    note.textContent=failures.length?'skipped · '+failures.join(' / '):'files verified · review before sending'
    const skipped=failures.length?'\n\nskipped\n'+failures.join('\n'):''
    if(!await confirmAction('queue '+batch.length+' plugins?',lines.join('\n')+skipped+'\n\nverify authors and compatibility. no transfer yet.'))return
    fresh();requireThat(plugin===before&&!selected.size,'queue changed')
    plugin=[...(before||[]),...batch];d.close();render();msg(batch.length+' queued · review before sending')
   }finally{
    transaction=false
    if(updateAll)updateAll.disabled=!!cached||!candidates.length
   }
  }
  async function load(force=false){
   if(loading||transaction||saving)return
   if(updateAll){updateAll.disabled=true;table.hidden=true}
   loading=true;reload.disabled=true;info.textContent='checking versions…'
   try{
    const result=await versions(inv,demo,force)
    if(!d.open)return
    if(inv!==current()||demo!==mock){info.textContent='inventory changed · reopen this window';table.hidden=true;return}
    tags=result.tags;catalog=result.catalog;info.textContent=result.message
    draw()
   }finally{loading=false;reload.disabled=false}
  }
  pick.onchange=safe(note,async()=>{
   archives=[];draw()
   const id=pick.value
   if(!sessions.some(s=>s.id===id)){note.textContent='unlisted plugins stay unchanged';return}
   note.textContent='verifying session files…'
   const files=await bridge({diskMedia:'sessionPlugins',session:id})
   if(pick.value!==id)return
   const items=[]
   for(const f of files){
    try{items.push(describePlugin(f.name,Uint8Array.from(atob(f.data),c=>c.charCodeAt(0))))}catch{}
   }
   archives=items;draw()
   note.textContent=items.length+' session knls · '+(files.length-items.length)+' unreadable · only missing files will be queued. enabled states are not stored on disk.'
  })
  reload.onclick=safe(note,()=>load(true))
  save.onclick=safe(note,async()=>{
   fresh();const text=name.value.trim().toLowerCase()
   requireThat(text&&!profiles.some(p=>p.name===text),'choose a unique profile name')
   const p={name:text,id:String(Date.now()),items:snapshot(inv).map(x=>({...x,on:edits.get(x.name)??x.on}))}
   requireThat(p.items.length,'no knls found')
   const next=[...profiles,p];await store(JSON.stringify(next));profiles=next;edits.clear();archives=[];name.value='';choices(p.id);draw()
  })
  forget.onclick=safe(note,async()=>{
   const id=pick.value
   if(!await confirmAction('forget profile?','remove the local profile only. installed plugins stay unchanged.'))return
   const next=profiles.filter(p=>p.id!==id);await store(JSON.stringify(next));profiles=next;archives=[];choices();draw()
  })
  deps.onclick=safe(note,()=>stage(candidates))
  apply.onclick=safe(note,()=>{
   fresh();requireThat(!plugin&&!selected.size&&!transaction,'clear pending actions first')
   const off=new Set(inv.off),rows=[]
   for(const x of report)if(['enable','disable'].includes(x.change)){
    rows.push(x.row);if(x.change==='enable')off.delete(x.name);else off.add(x.name)
   }
   if(rows.length){d.close();return action('toggle',rows[0],'profile',rows,false,{inv,off:[...off],name:pick.selectedOptions[0].textContent})}
  })
  save.disabled=forget.disabled=apply.disabled=deps.disabled=true
  if(updates)return safe(info,()=>load(false))()
  await safe(note,async()=>{profiles=JSON.parse((await store()).value);if(!demo)sessions=await bridge({diskMedia:"sessions"});ready=true;choices();draw();if(session&&sessions.some(x=>x.id===session)){pick.value=session;await pick.onchange()}await load()})()
 }
})()
