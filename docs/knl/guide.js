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
