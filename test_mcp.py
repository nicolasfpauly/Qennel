from pathlib import Path as P
import json,sys,tempfile,os,subprocess,shutil
bundle=P(sys.argv[1]).resolve()
with tempfile.TemporaryDirectory() as tmp:
 home=P(tmp)
 builds=home/'source'
 shutil.copytree(bundle/'Builds',builds)
 (home/'settings.json').write_text(json.dumps(dict(root=str(builds))))
 process=subprocess.Popen([str(bundle/'Qennel.app/Contents/MacOS/Qennel'),'--mcp'],stdin=-1,stdout=-1,text=True,env=dict(os.environ,QENNEL_HOME=tmp))
 def rpc(method,**params):
  process.stdin.write(json.dumps(dict(jsonrpc='2.0',id=1,method=method,params=params))+'\n');process.stdin.flush()
  return json.loads(process.stdout.readline())
 def call(name,**kwargs):
  r=rpc('tools/call',name=name,arguments=kwargs)['result']
  assert not r.get('isError'),r
  return json.loads(r['content'][0]['text'])
 assert rpc('initialize',protocolVersion='2025-06-18')['result']['serverInfo']['version']=='2.2.10'
 print([t['name'] for t in rpc('tools/list')['result']['tools']])
 assert 'error' in rpc('tools/call',name='flash',arguments={})
 b=call('list_firmware_builds')['builds'][0]
 assert b['trusted']
 i=b['id']
 for op in ['verify_firmware','register_firmware_build']:
  assert call(op,id=i)['trusted']
 for op in ['prepare_flash','install_plugin']:
  assert call(op,id=i)['armed']==False
  assert call('get_flash_status')['state']['phase']=='idle'
 assert 'error' in rpc('tools/call',name='prepare_flash',arguments={'id':'../test'})
 assert rpc('tools/call',name='prepare_flash',arguments={'id':'0'*64})['result']['isError']
 def damage(path):
  with path.open('r+b') as f:f.write(b'bad')
 damage(next(builds.glob('*/*.op1')))
 a=call('list_firmware_builds');assert a['issues'] and len(a['builds'])==1
 damage(next(home.glob('History/*/*.op1')))
 assert not call('list_firmware_builds')['builds']
 assert rpc('tools/call',name='verify_firmware',arguments={'id':i})['result']['isError']
 process.stdin.close();assert process.wait(timeout=4)==0
 print('MCP, queue, SHA and archive OK')
