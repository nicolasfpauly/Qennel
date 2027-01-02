const fs=require('fs'),assert=require('node:assert/strict')
const window=globalThis,els={},document={createElement(tag){return {tag,value:'',selectedIndex:0,style:{},children:[],addEventListener(){},setAttribute(k,v){this[k]=v},append(...a){this.children.push(...a)},replaceChildren(){this.children=[]},set id(id){els[id]=this},showModal(){this.open=true},close(){this.open=false},remove(){},get selectedOptions(){return this.children.filter(x=>x.value===this.value)}}},getElementById:id=>els[id]??=document.createElement('div')}
document.body=document.createElement('body')
const html=fs.readFileSync('Qennel.html','utf8')
eval(html.split('<script>')[1].split('</script>')[0]+'\n'+fs.readFileSync('intelligence.js','utf8').replace(" if(!window.webkit"," window.webkit={messageHandlers:{midi:{postMessage:async()=>({value:'[]'})}}};if(!window.webkit")+'\n;('+(async function(){
 mock=true;inventory=sample()
 window.refreshUpdates()
 await $('plans').onclick()
 assert.equal($('plans')['data-available'],'yes')
 const sheet=document.body.children.at(-1)
 assert.equal(sheet.children[0].children[0].textContent,'updates')
 assert.equal(sheet.children[3].children.length,2)
 assert.equal(sheet.children[1].children[0].hidden,true)
 const bulk=sheet.children[4].children.find(x=>x.textContent==='update all')
 assert.equal(bulk.disabled,false)
 await bulk.onclick()
 assert.equal(sheet.children[5].textContent,'demo · '+sheet.children[3].children[1].children[0].textContent+' · no downloads')
 plugin=[{name:sheet.children[3].children[1].children[0].textContent}]
 await sheet.children[1].children.at(-1).onclick()
 assert.equal(bulk.disabled,true)
 plugin=null
 sheet.close();document.body.children.pop()
 offline=true;window.refreshUpdates()
 assert.equal($('plans')['data-available'],'no')
 offline=false;await $('profiles').onclick()
 const all=()=>{function flat(n){return [n,...n.children.flatMap(flat)]}return flat(document.body)}
 const button=t=>all().find(e=>e.textContent===t)
 const checks=all().filter(x=>x.type==='checkbox')
 assert(checks.length>0,JSON.stringify(all().map(x=>x.textContent)).slice(-250))
 checks[0].checked=!checks[0].checked;checks[0].onchange()
 all().find(e=>e.placeholder).value='live'
 await button('save profile').onclick()
 assert.equal(button('apply profile').disabled,false,JSON.stringify(all().map(x=>x.textContent)).slice(-340))
 console.log('demo profile saved, toggle planned')
 mock=false
 const names=['bad','capture','other']
 inventory={off:[],rows:names.map(n=>['synth',n,'knl','plugins/'+n+'.knl','1','', '200','01','loaded'])}
 const requests=[],writes=[]
 window.webkit.messageHandlers.midi.postMessage=async body=>{
  if(body.ignoredUpdates){writes.push(body.ignoredUpdates);return true}
  if(body.releaseCheck)return {}
  if(body.oplug==='catalog')return JSON.stringify({plugins:names.map(n=>({owner:'test',latest_version:'2',releases:[{version:'2',withdrawn:false,files:[{filename:n+'.knl',format:'knl',firmwares:['hundekraft'],download_url:n}]}]}))})
  requests.push(body.oplug)
  if(body.oplug==='bad')throw Error('network failure')
  return fs.readFileSync('capture.knl','base64')
 }
 await $('plans').onclick()
 const dialog=document.body.children.at(-1)
 const update=dialog.children[4].children.at(-1)
 let review
 $('modal').showModal=function(){review=$('question').textContent;this.returnValue='no';queueMicrotask(()=>this.onclose())}
 await update.onclick()
 assert.deepEqual(requests,names)
 assert.match(review,/capture by test/)
 assert.match(review,/bad · network failure/)
 assert.match(review,/other · unexpected plugin identity/)
 assert.equal(plugin,null)
 assert.equal(update.disabled,false)
 console.log('partial update, identity checks and cancellation OK')
 const table=dialog.children[3],toggle=dialog.children[1].children.at(-2)
 const ignore=async key=>table.children.find(row=>row.children[0].textContent===key).children.at(-1).onclick()
 await ignore('bad');await ignore('other')
 assert.deepEqual(writes.at(-1),['bad','other'])
 assert.equal($('plans')['aria-label'],'1 plugin update available')
 requests.length=0
 await update.onclick()
 assert.deepEqual(requests,['capture'])
 await ignore('capture')
 assert.equal(update.disabled,true)
 assert.equal($('plans')['data-available'],'no')
 toggle.onclick()
 assert.equal(table.children.length,4)
 assert.equal(update.hidden,true)
 await ignore('bad')
 assert.deepEqual(writes.at(-1),['capture','other'])
 toggle.onclick()
 assert.equal(table.children[1].children[0].textContent,'bad')
 assert.equal(update.disabled,false)
 console.log('ignore, badge, bulk exclusion and restore OK')
 dialog.close();offline=true
 await $('plans').onclick()
 const off=document.body.children.at(-1)
 off.children[2].children[0].value='scale.knl'
 await off.children[2].children[1].onclick()
 assert.deepEqual(writes.at(-1),['capture','other','scale'])

 off.close()
 lastScan={...inventory,time:Date.now(),core:'test'}
 inventory=null
 assert.equal(listedPlugins(),lastScan)
 requests.length=0
 await $('plans').onclick()
 const history=document.body.children.at(-1)
 const nodes=x=>[x,...x.children.flatMap(nodes)]
 const buttons=nodes(history).filter(x=>x.tag==='button'&&['queue','update all'].includes(x.textContent))
 assert.equal(buttons.length,2)
 assert(buttons.every(b=>b.disabled))
 assert(nodes(history).some(x=>x.textContent==='bad'))
 assert.deepEqual(requests,[])
 assert.equal(inventory,null)
 console.log('offline comparison and device action lock OK')
})+')()')
