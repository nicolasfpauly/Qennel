import json,subprocess,random,array,collections,concurrent.futures,sys,hashlib
from pathlib import Path
out=Path(sys.argv[1]) if len(sys.argv)>1 else Path('build/synth')
bank=json.load(open('presets.json'))
html=Path('Qennel.html').read_text()
js=html[html.index('const synthDefaults='):html.index('function soundRow(')]
js+='let seed=119;Math.random=()=>((seed=Math.imul(seed,1664525)+1013904223>>>0)/4294967296);console.log(JSON.stringify([...synthDefaults.keys()].flatMap(e=>Array.from({length:8},(_,i)=>makeSound(e,"gen"+i)))))'
extras=json.loads(subprocess.check_output(['node','-e',js]))
def check(e):
 rows=[r['patch'] for r in bank if r['engine']==e]
 rows.extend(r for r in extras if r['type']==e)
 hashes=set()
 for r in rows:
  args=[str(out/e)]+list(map(str,r['knobs']+r['adsr'][:4]+[r['octave']]+r.get('eng_data',{}).get('p',[])))
  proc=subprocess.run(args,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=4)
  assert proc.returncode==0 and len(proc.stdout)==176400,(e,r['name'],proc.returncode,proc.stderr[:50])
  a=array.array('h',proc.stdout)
  peak=max(map(abs,a));hashes.add(hashlib.sha1(proc.stdout).digest())
  assert 100<=peak<=8701,(e,r['name'],peak)
 if len(hashes)<len(rows):print(e,len(hashes),len(rows))
 return len(rows)
engines=Path("build/engines.txt").read_text().splitlines()
with concurrent.futures.ThreadPoolExecutor(5) as x:print(len(engines),sum(x.map(check,engines)))
