const window=globalThis, elements={}
const document={getElementById:id=>elements[id]??={value:'',selectedIndex:0,append(){},replaceChildren(){}},createElement:()=>({append(){}})}
class TextDecoder{decode(bytes){return utf8(Array.from(bytes))}}
class TextEncoder{encode(text){return Uint8Array.from(unescape(encodeURIComponent(text)),c=>c.charCodeAt(0))}}
let timerID=0
const timers=new Map()
function setTimeout(fn,ms){timers.set(++timerID,fn);schedule(timerID,ms);return timerID}
function clearTimeout(id){timers.delete(id)}
function tick(id){const f=timers.get(id);timers.delete(id);if(f)f()}
window.webkit={messageHandlers:{midi:{postMessage:async body=>{
 const answer=nativeSend(body)
 if(typeof answer==='string')throw Error(answer)
 return answer
}}}}
class ImageData{constructor(pixels,w,h){this.data=png(Array.from(pixels),w,h);if(!this.data)throw Error('png encoding failed')}}
const surface=document.getElementById('screen')
surface.getContext=()=>({putImageData:image=>surface.image=image})
surface.toDataURL=()=> 'data:image/png;base64,'+surface.image.data
function request(line){rpc(line).then(outputLine,()=>outputLine('{"jsonrpc":"2.0","id":null,"error":{"code":-32603,"message":"Internal error"}}'))}
function btoa(s){return bytes64(Array.from(s,c=>c.charCodeAt(0)))}
function atob(s){
 const b=from64(s);let out=''
 for(let i=0;i<b.length;i+=8192)out+=String.fromCharCode(...b.slice(i,i+8192))
 return out
}
