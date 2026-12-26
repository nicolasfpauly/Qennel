const $=s=>document.querySelector(s)
const hk='hk 3.4 β25', kit='install with the other three <a href="#install">save and rename plugins</a>.'
const data=[
['clipeditor','clip editor','tape','0.1.6','trim, retime and fade a clip','shape a clip under the tape head, or open a file straight from library.',[
'stop over a clip. press lift + scissors.','turn green to slide, white for speed and orange for level. hold shift to adjust edges and fades.','press play to audition. shift + green saves a clip.'], 'for standard hk. use the <a href="https://github.com/nicolasfpauly/hundekraft-mods/blob/main/dist/nfp/clipeditor.knl">nfp build</a> only with nfp 4.9.0.'],
['library','library','tape','0.4.0','browse clips and save four-track loops','keep a phrase from one track or save all four lanes between the loop points.',[
'stop tape. hold tape for a clip, or shift + lift for a loop. hold for 2 s to save or 3 s to rename.','press shift + tape. turn blue for a source and green to audition.','in loops, toggle t1–t4, press lift and drop on an empty section with tape stopped.'],'a tap under 300 ms on shift + lift can cut audio. wait for the save tick. '+kit],
['keyvel','keyvel','keys','v10','play with touch sensitivity','use your touch to control volume, a synth parameter or an effect.',[
'tap shift + synth or shift + drum, then release.','turn blue to choose soft or hard. set the minimum with green and maximum with white.','press orange to switch targets. turn it to choose a parameter. try playing the same note softly and firmly.']],
['expression','expression','keys','v6','choke drum pads and bend notes','let a closed hi-hat cut off an open one, or use the arrow keys for pitch bends.',[
'on a sampled drum kit, open t2 and hold shift.','play a pad to select it. turn green to assign a group. put both hats in the same group.','on a compatible synth, hold shift on t2 and turn white to set arrows to pitch. shift + arrows now changes octave.'],'drum groups are for sampled kits. dbox and synthesised drums are excluded.'],
['gestures','gestures','controls','0.3.0','one set of rename controls','edit a name in place with the same four encoders across the preset and clip browsers.',[
'press green on an editable item. turn blue to move the cursor and green to change a letter.','press green to advance, white to backspace or shift + white to clear.','press shift + green to confirm or orange to cancel.'],kit],
['naming','naming','controls','0.5.0','save synth sounds and drum kits','save a new sound and keep holding to edit its name in the browser.',[
'in synth or drum mode, hold a sound key from 1 to 8.','release before 2 s to cancel. wait for the tick to confirm the write.','keep holding for 3 s to rename. if the browser cannot verify the new sound, select it manually and press green.'],'holding synth or drum with the sound key can overwrite the source. hk may need longer than 2 s. '+kit],
['fxpresets','fx presets','controls','0.4.0','store an effect, lfo or sequence','keep your effect settings, modulation or pattern for another sound.',[
'on the active page, hold t3 for fx, t4 for lfo or seq for endless and finger.','look for the countdown after 300 ms. release between 1 and 2 s to see cancelled.','hold for 2 s to save. keep holding for 3 s to start renaming the new preset.'],kit],
['capture','capture','system','0.2.0','save an op-1 screen to your mac','send the original op-1 display over usb midi to qennel.',[
'install capture.knl and restart. connect over usb in normal mode.','open the screen you want on the op-1.','choose capture in qennel and wait for the complete frame before saving the image.'],'experimental. live and gif recording require the experimental qennel 2.3 build and remain unverified on hardware.'],
['devices','devices','system','0.1.0','identify usb midi devices','remember usb midi device names and choose which connections should trigger a notification.',[
'enable usb host in settings. connect a usb midi device with an otg adapter.','press shift + help, then tap t4 until devices appears.','turn blue to browse names. press green to toggle alerts for the selected device.'],'experimental. white toggles op-1 sound globally. names can be truncated.'],
['scale','scale','keys','reference','map notes to a scale','choose which notes sound when you play outside the key.',[
'open settings and find notes.','select a root and a scale.','try snap to map notes into the scale, then mute to leave gaps instead.'],'reference build from nfp 4.9.0. the screen shows the intended layout.','nfp 4.9.0'],
['trigguard','trigger guard','keys','reference','filter accidental double triggers','reduce repeated triggers from a worn key without losing deliberate fast notes.',[
'open trigger guard and start with per note.','play the problem key repeatedly. increase the window only until the extra hits disappear.','try hold release for intermittent key releases.'],'unchanged hundekraft beta 25 reference plugin.'],
['qatsi','qatsi','sequencers','0.4.1 β','play and strum chords','turn a single note into a chord, a picking pattern or a progression.',[
'start the sequencer clock. on main, press a key for a major seventh.','press blue for strum. hold shift and turn blue to 1/16 and green to glass.','press blue again for prog. turn white to browse progressions.'],'requires the op1_key_velocity export, even with keyvel off.','hk 3.3.2 sdk','qatsi','main/qatsi.knl'],
['ploc','ploc','synths','0.7.0 rc1','play pitched drops of water','build a playable instrument out of drops, ripples and spray.',[
'select ploc in the synth browser and hold a note.','turn blue for flow, green for size, white for spray and orange for ripple.','hold shift and turn green for height, white for quality or orange for impact.'],'the preview shows 0.6.2. the 3.3 build combines the synth and controller.','hk 3.3','ploc','main/plugins/hundekraft-3.3/ploc.knl'],
['shanti','shanti','synths','0.8.0 β2','blend strings with a vocal drone','build a six-voice drone from plucked strings and vowel sounds.',[
'hold a chord. turn blue to bring out the harmonics.','turn green for resonance and drift. raise orange to blend in the voice.','sweep white slowly through a, au and m. turn orange past 95% and tilt the instrument.'],'','hk 3.3.2','tanpura-shanti','codex/initial-backup/shanti.knl'],
['transfer','transfer','tape','1.0.3','move four tracks to a tp-7','export four mono tracks over usb audio with the clip map at the end of the recording.',[
'check that the matching transfer api is already installed. turn blue towards the tp-7.','connect usb. wait for the arrow to stop blinking and check for four inputs.','start recording on the tp-7 before pressing play on the op-1. let the end metadata finish.'],'requires patched nfp 4.9.0 firmware. the plugin alone cannot enable transfer on standard hk.','nfp 4.9.0','transfer','main/dist/transfer.knl'],
['tapeedit','tape edit','tape','1.9.7 β','original clip library and loop tools','the earlier combined editor and browser for beta 22.',[
'stop over a clip and hold tape to save.','press shift + tape. choose a source with blue and a file with green.','press blue to cycle between duration, size and name only.'],'legacy build. avoid installing alongside library because both use shift + tape.','hk 3.4 β22','tapeedit','main/tapeedit.knl']
]
const photos=['clipeditor','library','keyvel','expression','scale','qatsi','ploc']
const root='https://github.com/nicolasfpauly/'
let active=0, filter='all'
const controls={
 clipeditor:[[44,175],[131,175]],library:[[131,262],[131,131]],keyvel:[[131,262],[44,131],[88,131]],
 expression:[[263,131],[131,262]],gestures:[[131,262],[593,65,31],[680,65,31]],
 naming:[219,263,307,351,483,527,571,614].map(x=>[x,131]),
 fxpresets:[[307,131],[351,131],[746,131]],capture:[],devices:[[131,262],[131,44],[351,131]],
 scale:[[417,65,31],[505,65,31],[593,65,31]],trigguard:[],
 qatsi:[[417,65,31]],ploc:[[417,65,31],[505,65,31],[593,65,31],[680,65,31]],
 shanti:[[417,65,31],[505,65,31],[593,65,31],[680,65,31]],transfer:[[417,65,31],[88,219]],
 tapeedit:[[131,262],[131,131]]
}
function picture(id,title,photo){
 const markers=controls[id].map(([x,y,r=19])=>'<circle cx="'+x+'" cy="'+y+'" r="'+r+'"/>').join('')
 const diagram='<span class="map"><img class="instrument" src="../op-1.svg" alt="original op-1 · '+title+'"><svg viewBox="0 0 828.3 308.3" aria-hidden="true">'+markers+'</svg></span>'
 const body=photo?'<img src="'+id+'.png" alt="'+title+' preview">':diagram
 $('#visual').innerHTML='<button aria-label="enlarge image">'+body+'</button>'
 $('#visual button').onclick=()=>{$('#zoom').innerHTML=body;$('dialog').showModal()}
 $('#counter').innerHTML=String(active+1).padStart(2,'0')+' / '+data.length+'　'+(photos.includes(id)?'<button id="toggle">'+(photo?'show controls':'show screen')+'</button>':markers?'controls':'op-1 original')
 if($('#toggle'))$('#toggle').onclick=()=>picture(id,title,!photo)
}
function show(n){
 active=(n+data.length)%data.length
 const [id,title,type,v,use,desc,steps,note='',firm=hk,repo='hundekraft-mods',file='main/dist/'+id+'.knl']=data[active]
 picture(id,title,photos.includes(id))
 $('#meta').textContent=type+'　/　'+v+'　·　'+firm
 $('#name').textContent=title
 $('#desc').textContent=desc
 $('#instructions').innerHTML=steps.map((s,i)=>'<div class="step"><span class="muted">0'+(i+1)+'</span><p>'+s+'</p></div>').join('')
 $('#note').innerHTML=note
 $('#note').hidden=!note
 $('#source').href=root+repo+(repo==='hundekraft-mods'&&['clipeditor','expression','keyvel','library','devices'].includes(id)?'/tree/main/modules/'+id:'')
 $('#download').href=root+repo+'/raw/'+file
 $('#download').textContent='download '+id+'.knl ↓'
 document.title=title+' · knl guide · qennel'
 document.querySelectorAll('.row').forEach(a=>a.setAttribute('aria-current',a.hash==='#'+id))
}
function go(i){
 show(i)
 history.replaceState(null,'','#'+data[active][0])
}
$('#prev').onclick=()=>go(active-1)
$('#next').onclick=()=>go(active+1)
$('dialog').onclick=()=>$('dialog').close()
function list(){
 const t=$('#search').value.toLowerCase().trim()
 const rows=data.filter(d=>(filter==='all'||d[2]===filter)&&[...d.slice(0,6),d[8]||hk].join(' ').includes(t))
 $('#count').textContent=rows.length
 $('#rows').innerHTML=rows.map(d=>'<a class="row" aria-current="'+(d===data[active])+'" href="#'+d[0]+'"><span>'+String(data.indexOf(d)+1).padStart(2,'0')+'</span><strong>'+d[1]+'</strong><span class="use">'+d[4]+'</span><span class="version">'+d[3]+'</span><span class="compat">'+(d[8]||hk)+'</span><svg viewBox="0 0 24 24"><path d="M5 19 19 5M5 5h14v14"/></svg></a>').join('')||'<p class="step" style="display:block">no matching plugins. <button id="reset">clear filters</button></p>'
 if(!rows.length)$('#reset').onclick=()=>{$('#search').value='';$('.filters button').click()}
}
for(const cat of ['all',...new Set(data.map(d=>d[2]))]){
 const b=document.createElement('button')
 b.textContent=cat;b.setAttribute('aria-pressed',cat===filter)
 b.onclick=()=>{filter=cat;document.querySelectorAll('.filters button').forEach(x=>x.setAttribute('aria-pressed',x===b));list()}
 $('.filters').append(b)
}
$('#search').oninput=list
function route(){
 const n=data.findIndex(d=>'#'+d[0]===location.hash)
 if(n>=0){show(n);$('#viewer').scrollIntoView()}
}
window.addEventListener('hashchange',route)
$('#rows').addEventListener('click',e=>{if(e.target.closest('a')?.hash===location.hash)route()})
list();show(0);route()
