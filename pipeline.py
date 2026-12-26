"""Qennel: rebuild the pinned 490 profile, then publish an atomic build directory."""
import hashlib,datetime,json,os,re,shutil,sys,tempfile,subprocess,zipfile,struct,zlib
from pathlib import Path as P
FINAL='931406173b45e41e7b424d14f10f0069b6e9ef7e0191ea36c12bb627eacd37c4'
PIN={'r490/firmware/op1_246.op1':'c5315218f825f143b415ca554516541898abee843d3a236df0b54c04e1fb13a9','secure3.54.0.op1':'10e0eb1dfe2e3bfded142d9d4dba72f7dc424a609cab501c4eb163848a347e33','r490/build_nfp.py':'0c3aa8887c46107560ccb7fa8adfcba19f7e96b28448876260982195a9986c52','r490/normalise.py':'0a97d750b142a4e1134473222a486a909111c2fd01c44631bf8150ed741bf226','verify490.py':'3e6cbcefdf0b7ff31512d560f6f3328bf6e55d62e840a2be58d9ca1829e15a0e','TRANSFER-1.0.3-test-NFP490.zip':'71ba4bd0ffeddf7e9b4d9b653cd7957102f2300b0c6bb344013ac26998ae2869'}
def sha(b):return hashlib.sha256(b).hexdigest()
def check(ok,msg):
 if not ok:raise ValueError(msg)
def publish(work,out):
 os.chdir(work)
 sys.path[:0]=[str(work/'r490/tools/firmware'),str(work/'r490/ext/kennel/tools/kennel')]
 import runtime as R,reloc
 image=P('s490.op1').read_bytes()
 check(sha(image)==FINAL,'Unknown final image')
 report=json.loads(P('r490.build.json').read_text())
 check(report['output_sha256']==sha(P('r490.op1').read_bytes()) and report['expected_sha256']==PIN['secure3.54.0.op1'],'Intermediate mismatch')
 files={m.name:b for m,b in R.unpack(image)}
 ldr=files['OP1_vdk.ldr']
 R.validate_ldr(ldr)
 seg={};i=0
 while i<len(ldr):
  flags,addr,n,_=struct.unpack_from('<4I',ldr,i);i+=16
  if flags&256:continue
  seg[addr]=ldr[i:i+n];i+=n
 # Pinned __core_ro_end, __far2_text_start/end from the verified 490 ELF.
 core='%08x'%zlib.crc32(seg[0x1e00000][:0xdb35c]+seg[0x2b00000][:0x1c340])
 check(core=='ee8adcdb','Core mismatch')
 sdk=P('r490/ext/kennel/synth_sdk')
 exports=set(re.findall(r'"(_[a-zA-Z0-9_]+)"',(sdk/'kennel/kn_exports.c').read_text()))
 def plugin(data):
  p=reloc.parse(data)
  return dict(name=p['type_name'],api=p['api_version'],crc='%08x'%p['crc32'],sha256=sha(data))
 included=[dict(plugin(data),path=k) for k,data in files.items() if k.endswith('.knl')]
 check('content/tapes.knl' not in files and 'content/transfer.knl' in files,'Package mismatch')
 z=zipfile.ZipFile('TRANSFER-1.0.3-test-NFP490.zip')
 check(z.read('Source/transfer_api.h')==(sdk/'screens/transfer_api.h').read_bytes(),'ABI mismatch')
 ext={}
 for folder,version in [('Install','1.0.3'),('Rollback','1.0.2')]:
  data=z.read(folder+'/transfer.knl')
  p=reloc.parse(data)
  check(p['type_name']=='transfer' and '_kn_transfer_register' in p['imports'] and set(p['imports'])<=exports,'Transfer imports')
  for base in [0x1000000,0x1200000]:reloc.relocate(p,base,{n:0x1800000+4*i for i,n in enumerate(p['imports'])},stubs=True)
  ext[folder]=dict(plugin(data),version=version,file=folder+'.knl',abi='kn_transfer_register/v1')
 now=datetime.datetime.now(datetime.timezone.utc)
 stamp=now.strftime('%Y%m%d-%H%M%S-%f')
 rules=dict(included=included,external=[ext['Install']],rollback=ext['Rollback'],renamed={},replaced={},obsolete=[],incompatible=['tapes'],before=[],after=['transfer'],preferences={'strategy':'preserve','backup':['disabled-names']},knownKeep=['expression','qatsi'],abiSHA256=sha(z.read('Source/transfer_api.h')))
 manifest=dict(schema=1,target='OP-1 OG',hk='3.4 beta 25',nfp='4.9.0',date=now.isoformat(),modules=['Transfer','REEL 1.0.2','TapeEdit 1.13.0'],notes='Transfer 1.0.0 inclus, 1.0.3 après redémarrage. Sans Four Tapes.',filename='NFP490.op1',sha256=FINAL,core=core,workshop=report,migration=rules)
 out.mkdir(parents=True,exist_ok=True)
 with tempfile.TemporaryDirectory(dir=out,prefix='.tmp-') as t:
  dest=P(t)
  (dest/'NFP490.op1').write_bytes(image)
  for name in ext:(dest/ext[name]['file']).write_bytes(z.read(name+'/transfer.knl'))
  (dest/'NFP490.sha256').write_text(FINAL+'  NFP490.op1\n')
  (dest/'NFP490.build.json').write_text(json.dumps(manifest,indent=2,ensure_ascii=False))
  dest.rename(out/stamp)
 print(out/stamp)
def main():
 root,out=map(lambda x:P(x).resolve(),sys.argv[1:3])
 check(sys.flags.optimize==0,'Disable -O')
 base_name='r490/firmware/op1_246.op1'
 args=sys.argv[3:]
 check(args in ([],['--publish-only']) or (len(args)==2 and args[0]=='--base'),'invalid arguments')
 base=(P(args[1]) if len(args)==2 else root/base_name).read_bytes()
 for name,h in PIN.items():check(sha(base if name==base_name else (root/name).read_bytes())==h,name)
 if sys.argv[3:]==['--publish-only']:return publish(root,out)
 with tempfile.TemporaryDirectory() as t:
  w=P(t)
  shutil.copytree(root/'r490',w/'r490',symlinks=True,ignore=lambda p,n:['build','firmware'] if P(p)==root/'r490' else [])
  (w/base_name).parent.mkdir()
  (w/base_name).write_bytes(base)
  for name in PIN:
   if '/' not in name:shutil.copy2(root/name,w/name)
  def run(*args,cwd=w):subprocess.run([sys.executable,*args],cwd=cwd,check=True)
  run('build_nfp.py','--firmware','firmware/op1_246.op1','--toolchain','toolchain/bfin/bin','--output','../r490.op1',cwd=w/'r490')
  run('normalise.py','../r490.op1','../secure3.54.0.op1','../s490.op1',cwd=w/'r490')
  (w/'check490').mkdir()
  for name in ('transfer','reel','tapeedit','fxpresets'):
   f='r490/build/generated/files/'+name+'.knl'
   if (w/f).exists():shutil.copy2(w/f,w/'check490')
  check((w/'check490/transfer.knl').is_file(),'Missing transfer')
  run('verify490.py')
  publish(w,out)
if __name__=='__main__':main()
