from pathlib import Path
import json,subprocess,concurrent.futures,sys,re,os
sdk=Path('host/sdk').resolve()
out=Path('build/synth');out.mkdir(exist_ok=True,parents=True)
def build(p):
 d=json.load(open(p));e=d['name']
 if d['kind']!='synth' or e in 'wavetable taffy elg pew reactor yokai'.split() or (sys.argv[1:] and e not in sys.argv[1:]):return
 src=[str(p.parent/f) for f in d['sources'] if f.endswith('.c')]
 flags=['-D'+flag for key,flag in [('input_engine','INPUT'),('own_envelope','OWN'),('sum_block','SUM')] if d.get(key)]
 if e=='snap':flags+=['-DSNAP_TEST_INPUT']
 if e=='vox':flags+=['-DVOX']
 if e=='granular':flags+=['-DGRAIN']
 if e=='strum':
  flags+=['-DQ_STRUM']
  (out/'bank.S').write_text('.section __TEXT,__const\n.p2align 4\n.globl _q_bank\n_q_bank:\n.incbin "'+str(sdk/'strum_samples.bin')+'"\n.space 32\n')
  src.append(str(out/'bank.S'))
 cmd=['cc','-target','arm64-apple-macosx13.0',*flags,'host/extra.c' ,'-DOP1_HOST','-DENGINE_HOST_TEST','-Ihost','-I'+str(sdk),'-I'+str(p.parent),'-O2','-fwrapv','-Wno-everything','-Wl,-dead_strip','-DENGINE='+d['symbol'],'host/run.c',*src,'-o',str(out/e)]
 subprocess.run(cmd,check=True)

with concurrent.futures.ThreadPoolExecutor(6) as x:list(x.map(build,sdk.glob('plugins/*/plugin.json')))

for engine,flag in [('iter','LAB_MODEL'),('yokai','ROOM_MODEL')]:
 subprocess.run(['cc','-target','arm64-apple-macosx13.0','-O2','-fwrapv','-DOP1_HOST','-D'+flag,'-DENGINE=q_model','-Ihost','-Ihost/sdk','host/run.c','host/models.c','-o',str(out/engine)],check=True)
if len(sys.argv)==1:
 engines=[p.parent.name for p in sdk.glob('plugins/*/plugin.json')]+['iter','yokai']
 assert len(engines)==38
 for e in engines:
  subprocess.run(['codesign','--force','--sign','-',str(out/e)],stderr=subprocess.PIPE,check=True)
 Path('build/engines.txt').write_text('\n'.join(sorted(engines))+'\n')
