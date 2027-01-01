const fs=require('fs'),assert=require('node:assert/strict')
const window=globalThis,els={},document={createElement(tag){return {tag,value:'',selectedIndex:0,style:{},children:[],addEventListener(){},setAttribute(){},append(...a){this.children.push(...a)},replaceChildren(){this.children=[]},set id(id){els[id]=this},showModal(){this.open=true},close(){this.open=false},remove(){},get selectedOptions(){return this.children.filter(x=>x.value===this.value)}}},getElementById:id=>els[id]??=document.createElement('div')}
document.body=document.createElement('body')
const html=fs.readFileSync('Qennel.html','utf8')
eval(html.split('<script>')[1].split('</script>')[0]+'\n'+fs.readFileSync('intelligence.js','utf8').replace(" if(!window.webkit"," window.webkit={messageHandlers:{midi:{postMessage:async()=>({value:'[]'})}}};if(!window.webkit")+'\n;('+(async function(){
 mock=true;inventory=sample()
 await $('plans').onclick()
 const all=()=>{function flat(n){return [n,...n.children.flatMap(flat)]}return flat(document.body)}
 const button=t=>all().find(e=>e.textContent===t)
 const checks=all().filter(x=>x.type==='checkbox')
 assert(checks.length>0,JSON.stringify(all().map(x=>x.textContent)).slice(-250))
 checks[0].checked=!checks[0].checked;checks[0].onchange()
 all().find(e=>e.placeholder).value='live'
 await button('save profile').onclick()
 assert.equal(button('apply profile').disabled,false,JSON.stringify(all().map(x=>x.textContent)).slice(-340))
 console.log('demo profile saved, toggle planned')
})+')()')
