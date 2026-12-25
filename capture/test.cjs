const {execFileSync}=require('node:child_process'),assert=require('node:assert'),fs=require('fs')
const html=fs.readFileSync('Qennel.html','utf8')
eval(html.slice(html.indexOf('let captureWait='),html.indexOf("$('screenshot').onclick"))+'\n;('+function(){
for(const w of [320,376,400]){
 const packets=execFileSync(process.argv[2],[String(w)],{maxBuffer:1000000})
 const data=new Uint8Array(w*w*2)
 let count=0,last=null
 for(let off=0;off<packets.length;off+=45){
  const n=off===0?0:off===45?1:off/45-1
  const p=packets.subarray(off,off+45)
  let a=null
  captureWait={n,resolve:b=>{a=b}}
  if(off===45){const bad=Buffer.from(p);bad[11]^=1;receiveCapture(bad);assert(!a)}
  receiveCapture(p.slice(0,7));receiveCapture([248]);receiveCapture(p.slice(7))
  assert(a)
  if(!n){assert.deepEqual(a.slice(0,2),[w,339]);continue}
  if(off===90){assert.deepEqual(a,last);continue}
  last=a;count=addPixels(data,w,count,a)
 }
 assert.equal(count,w*w/2)
 for(let y=0;y<w/2;y++)for(let x=0;x<w;x++){
  const p=w!==400&&x%8?0:(x*1237+y*73)&65535,j=(y*w+x)*4
  assert.deepEqual([...data.slice(j,j+4)],[Math.round((p>>11)*255/31),Math.round(((p>>5)&63)*255/63),Math.round((p&31)*255/31),255])
 }
 console.log(w,count,'pixels OK')
}
}.toString()+')()')
