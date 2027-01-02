const fs=require('node:fs'), assert=require('node:assert/strict'), vm=require('node:vm')
for(const path of ['docs/index.html','docs/knl/index.html']){
 const html=fs.readFileSync(path,'utf8')
 const nav=html.split('<header>')[1].split('</header>')[0]
 assert.deepEqual([...nav.matchAll(/title="([^"]+)"/g)].map(m=>m[1]),['github','index'])
 const index=nav.match(/href="#([^"]+)" aria-label="index"/)[1]
 assert(html.includes('id="'+index+'"'))
 assert(html.includes('search.js') && html.includes('hidden id="find"'))
}
const app=fs.readFileSync('Qennel.html','utf8'), commands=[], buttons={}
const $=id=>buttons[id]??={setAttribute(k,v){this[k]=v}}
vm.runInNewContext(app.slice(app.indexOf('let selectedGuide='),app.indexOf('const cols=',app.indexOf('let selectedGuide=')))+`
tab('guide');chooseGuide('knls');tab('plugins');tab('guide');tab('guide','knl-shanti');tab('guide','ref-qatsi')
`,{$,reader:c=>commands.push(c),browserUI:true,document:{querySelectorAll:()=>['guide','plugins'].map(tab=>({classList:{toggle(){}},dataset:{tab}}))},window:{},liveOn:false,closeInfo(){}})
assert.deepEqual(commands,['field','knls','hide','knls','knl-shanti','ref-qatsi'])
assert.equal($('chooseField')['aria-pressed'],'true')
console.log('Guide switching, deep links and menu order OK')
// Ignore asset cache revisions, as the offline guide bundler does.
const knls=fs.readFileSync('docs/knl/index.html','utf8')
 .replace(/((?:src|srcset)="[^"?]+)\?v=[a-z0-9._-]+"/gi,'$1"')
const screens=[...knls.matchAll(/(?:src|srcset)="(screens\/[^"]+\.svg)"/g)].map(m=>m[1])
assert.doesNotMatch(knls,/notification[.]h|#notifications|id="notifications"/)
assert(screens.includes('screens/shanti.svg') && screens.includes('screens/capture.svg'))
for(const id of ['jackpot','carlton','clipeditor','expression-drum','ploc','transfer','countin','speak','spell']){
 const figure=knls.split('<article id="'+id+'">')[1].split('</figure>')[0]
 const src=figure.match(/<figure><img src="(screens\/[^"]+\.svg)"/)?.[1]
 assert(src,id+' needs a direct SVG preview')
 const svg=fs.readFileSync('docs/knl/'+src,'utf8')
 assert.match(svg,/viewBox="0 0 320 160"/)
 assert.doesNotMatch(svg,/crispEdges|pixelated|<script/)
 assert.match(svg,/@media \(prefers-reduced-motion: no-preference\)\s*\{[\s\S]*@keyframes/)
 for(const [,name] of svg.matchAll(/animation:([a-z0-9]+)/gi)){
  assert(svg.includes('@keyframes '+name+'{'),name)
  assert(svg.includes('class="'+name+'"'),name)
 }
}
const inspectorImage='src="qennel-340.png"'
assert(knls.split('<section id="qennel">')[1].split('</section>')[0].includes(inspectorImage))
assert(fs.existsSync('docs/knl/qennel-340.png'))
assert.doesNotMatch(knls.replace(inspectorImage,''),/(?:src|href|srcset)="[^"]+\.(?:png|jpe?g|webp)\b/i)
for(const file of screens){
 const svg=fs.readFileSync('docs/knl/'+file,'utf8')
 assert.doesNotMatch(svg,/<(?:text|image|foreignObject)\b|font-family|data:image/i,file)
 const ids=new Set([...svg.matchAll(/\bid="([^"]+)"/g)].map(m=>m[1]))
 for(const [,id] of svg.matchAll(/href="#([^"]+)"/g))assert(ids.has(id),file+' missing '+id)
}
console.log(screens.length+' vector previews checked')
const section=vm.runInNewContext(app.slice(app.indexOf('const knlSections='),app.indexOf('function showItem('))+';knlSection')
const entries=[...knls.matchAll(/<article id="([^"]+)"/g)].map(m=>m[1])
for(const key of entries)assert.equal(section(key,''),key)
assert.equal(section('Expression','plugins/expression.knl'),'expression-keyboard')
assert.equal(section('shanti','plugins/tanpura-shanti.knl'),'shanti')
assert.equal(section('other','plugins/other.knl'),'')
assert.equal(section('Clip Editor',''),'clipeditor')
console.log(entries.length,'inspector destinations verified')

for(const id of entries){
 const entry=knls.split('<article id="'+id+'">')[1].split('</article>')[0]
 assert(entry.includes('<span>hk 3.4 β35</span>'),id)
 assert.match(entry,/\/raw\/[a-f0-9]{40}\/[^"]+\.knl"/,id)
}
assert.match(knls,/plugins\/hundekraft-3\.4\/ploc\.knl/)
assert.doesNotMatch(knls,/clicks only|0\.5\.7 and clip editor/)
const transfer=knls.split('<article id="transfer">')[1].split('</article>')[0]
assert.match(transfer,/3\.0\.1[\s\S]*β35[\s\S]*markers enabled/)
assert.match(transfer,/eight channels as four stereo pairs/)
assert.match(transfer,/transfer\.knl\/raw\/[a-f0-9]{40}\/dist\/transfer\.knl/)
assert.doesNotMatch(knls,/firmware patcher|github\.io\/transfer\.knl|except for [^\n]*#transfer|four mono tracks/i)
const css=fs.readFileSync('docs/knl/guide.css','utf8')
assert.match(css,/figure>picture>img\{[^}]*width:100%[^}]*height:auto/)
assert.match(css,/figure>picture>img\{[^}]*border-radius:2%\/4%/)
console.log('Transfer installation and shared picture sizing OK')

const chapter=id=>knls.split('<section id="'+id+'">')[1].split('</section>')[0]
assert.match(knls, /cue\.knl<\/a>\s*<a href="#countin"><span>1\.7<\/span>/)
assert.match(chapter('tape'), /<article id="cue">[\s\S]*?<\/article>\s*<article id="countin">/)
for(const [name,version] of [['cue','0.1.6'],['countin','0.1.3']]){
 const article=chapter('tape').split('<article id="'+name+'">')[1].split('</article>')[0]
 assert(article.includes('src="screens/'+name+'.svg"'))
 assert.equal(knls.split('<article id="'+name+'">').length,2)
 assert(article.includes('<span>'+version+'</span><span>hk 3.4 β35</span>'))
 assert(article.includes('/dist/'+name+'.knl"'))
 assert.equal(section(name,'plugins/'+name+'.knl'),name)
}
assert.equal(section('countin','content/countin.knl'),'')
const mainTabs=[...app.split('<nav>')[1].split('</nav>')[0].matchAll(/data-tab=(\w+)/g)].map(m=>m[1])
assert.deepEqual(mainTabs,['plugins','presets','library','audio','storage','guide','developer'])
const menu=mainTabs.map(tab=>({dataset:{tab},classList:{toggle(_,on){this.active=on}}}))
const context={$,browserUI:true,document:{querySelectorAll:()=>menu},window:{},liveOn:false,closeInfo(){},reader(){},busy:false,sent:false}
vm.runInNewContext(app.slice(app.indexOf('const sectionParent='),app.indexOf('const cols=',app.indexOf('const sectionParent=')))+';window.last=lastSection',context)
for(const [target,parent] of [['projects','audio'],['firmware','developer'],['capture','developer'],['audio','audio'],['developer','developer']]){
 context.tab(target)
 assert.deepEqual(menu.filter(b=>b.classList.active).map(b=>b.dataset.tab),[parent])
 assert.deepEqual([...mainTabs,'projects','firmware','capture'].filter(id=>!$(id).hidden),[target])
 assert.equal(context.window.last[parent],target)
}
assert(app.includes('data-tab=audio>tape</button>'))
assert(app.includes('data-tab=developer>dev</button>'))
context.tab('capture')
context.liveOn=true
context.endLive=()=>{context.liveOn=false}
context.tab('firmware')
assert.equal(context.liveOn,false)
assert.equal($('capture').hidden,true)
