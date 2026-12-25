import json,subprocess,ctypes,random,math
from ctypes import c_int16,c_int,POINTER
subprocess.run(['cc','-dynamiclib','build/Preview.o','-o','build/testpreview.dylib'],check=True)
render=ctypes.CDLL('build/testpreview.dylib').q_render
render.argtypes=[c_int,POINTER(c_int16),POINTER(c_int16),c_int,POINTER(c_int16)]
render.restype=None
bank=json.load(open('presets.json'))
for idx,e in enumerate('wavetable taffy pew elg reactor'.split()):
 levels=[]
 for r in bank:
  if r['engine']!=e: continue
  p=r['patch']
  out=(c_int16*88200)()
  render(idx,(c_int16*8)(*p['knobs']),(c_int16*4)(*p['adsr'][:4]),p['octave'],out)
  peak=max(map(abs,out))
  assert peak>0 and peak<13000 and abs(out[-1])<4,(r['name'],peak)
  levels.append(peak)
 print(e,len(levels),min(levels),max(levels))
