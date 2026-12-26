// Keep the address of a chapter or entry shareable without requiring JavaScript to read it.
document.querySelectorAll('article').forEach(entry=>{
 const link=document.createElement('a')
 link.href='#'+entry.id
 link.textContent='copy link'
 link.addEventListener('click',async e=>{
   if(!navigator.clipboard)return
   e.preventDefault()
   try{
     await navigator.clipboard.writeText(link.href)
     link.textContent='copied ✓'
     setTimeout(()=>link.textContent='copy link',1500)
   }catch{location.hash=entry.id}
 })
 entry.querySelector('.links').append(link)
})

const demo=document.getElementById('rename-demo')
const play=document.getElementById('play-demo')
if(demo && play){
 let replay=0
 function start(){
  demo.src='rename.gif?play='+ ++replay
  play.textContent='replay rename demo ↻'
 }
 play.hidden=false
 play.onclick=start
 if(!matchMedia('(prefers-reduced-motion: reduce)').matches && 'IntersectionObserver' in window){
  const observer=new IntersectionObserver(entries=>{
   if(entries.some(entry=>entry.isIntersecting)){
    observer.disconnect()
    if(!replay)start()
   }
  },{threshold:.5})
  observer.observe(demo)
 }
}
