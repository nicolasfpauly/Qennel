const fs=require('fs'),window=globalThis,els={},document={createElement:()=>({append(){}}),getElementById:id=>els[id]??={append(){},replaceChildren(){},value:'',selectedIndex:0,showModal(){queueMicrotask(()=>{this.returnValue='yes';this.onclose()})}}}
const html=fs.readFileSync('Qennel.html','utf8')
const assert=require('assert')
eval(html.split('<script>')[1].split('</script>')[0].replace('setTimeout(resolve, ms)','setTimeout(resolve, 0)')+'\n;('+ (async()=>{
assert.match(html,/id=search type=search autocorrect="off" spellcheck="false"/)
$('demo').onclick()
$('search').value='key';$('search').oninput();$('all').onchange({target:{checked:true}})
assert.equal(visible.length,1);assert.equal($('search').value,'key')
const body=Uint8Array.from([1,0,248,129,224,7,31,0])
const data=Uint8Array.from([75,78,83,49,2,0,2,0,1,0,1,0,...word(1),...word(32),...word(require('zlib').crc32(body)),...body])
const frame=decodeShot(data)
assert.deepEqual([...frame.rgba],[0,255,0,255,255,0,0,255,0,0,255,255,255,0,0,255])
const bad=data.slice();bad[25]^=2;assert.throws(()=>decodeShot(bad))
setPorts=async()=>{}
ask=async(cmd,p)=>({code:0,data:cmd===1?Uint8Array.of(1,0,0,0,3,8):!p[0]?data.slice(0,24):Uint8Array.from([...p.slice(1),...data.slice(p[1],p[1]+3)])})
global.ImageData=class{constructor(bytes){assert.deepEqual(bytes,frame.rgba)}}
$('screen').getContext=()=>({putImageData(){}})
$('screen').toDataURL=()=> 'data:image/png;base64,ok'
assert.equal(await captureScreen(),'ok')
assert.equal(JSON.parse(await rpc('{"jsonrpc":"2.0","method":"tools/call","id":4,"params":{"name":"op1_capture"}}')).result.content[0].data,'ok')
console.log('Filter, SHOT, RGB565, CRC, MCP OK')
}).toString()+')()')
