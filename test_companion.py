"""Run against an extracted Qennel.app, using only synthetic audio in a private home."""
import hashlib, json, os, sqlite3, subprocess, sys, tempfile, uuid, wave
from pathlib import Path

with tempfile.TemporaryDirectory() as tmp:
    home = Path(tmp).resolve()
    sid = str(uuid.uuid4())
    disk = home/'Sessions'/sid/'disk'
    (disk/'tape').mkdir(parents=True)
    (disk/'library/clips').mkdir(parents=True)

    def write(p, n):
        with wave.open(str(p),'wb') as w:
            w.setparams((1,2,44100,0,'NONE',''))
            w.writeframes(bytes([n,12])*22050)
    for n in range(1,5):
        write(disk/f'tape/track_{n}.aif',n)
    for n in [1,9]:
        write(disk/f'library/clips/{n}.wav',n)
    db=sqlite3.connect(disk/'tape.db')
    db.executescript('create table clips(id,ch,start,stop); insert into clips values (0,0,0,22050);')
    db.close()
    files={str(p.relative_to(disk)):hashlib.sha256(p.read_bytes()).hexdigest() for p in disk.rglob('*') if p.is_file()}
    (disk.parent/'index.json').write_text(json.dumps(dict(id=sid,files=files)))
    proc=subprocess.Popen([str(Path(sys.argv[1]).resolve()/'Contents/MacOS/Qennel'),'--mcp'],text=True,env=dict(os.environ,QENNEL_HOME=str(home)),stdin=-1,stdout=-1)
    def rpc(method,**params):
        proc.stdin.write(json.dumps(dict(jsonrpc='2.0',method=method,id=1,params=params))+'\n')
        proc.stdin.flush()
        return json.loads(proc.stdout.readline())
    def call(tool,**args):
        reply=rpc('tools/call',name=tool,arguments=dict(id=sid,**args))
        assert not reply.get('error') and not reply['result'].get('isError'),reply
        return json.loads(reply['result']['content'][0]['text'])
    assert rpc('initialize')['result']['serverInfo']['version']=='3.3.0'
    assert 'error' in rpc('tools/call',name='plan_plugin_ram',arguments={'kib':0})
    assert 'error' in rpc('tools/call',name='compile_local_plugin',arguments={'source':'x'})
    assert 'error' in rpc('tools/call',name='make_audio_kit',arguments={'id':sid,'name':'x','paths':[]})
    assert call('verify_audio_session')['verified']
    assert 'library/clips/1.wav' in [r['path'] for r in call('list_session_audio')['rows']]
    audit=call('audit_audio_clips')
    assert sorted(x['exactMonoMatch'] for x in audit['files'])==[False,True],audit
    print('verified session and exact clip comparison ok',flush=True)
    kit=call('make_audio_kit',name='test hits',paths=['library/clips/1.wav']*24)
    assert Path(kit['path']).read_bytes().startswith(b'FORM') and kit['frames']==529200
    print('24 sounds to local inbox ok',flush=True)
    if '--stems' in sys.argv:
        stems=call('export_audio_stems')
        assert len(list(Path(stems['folder']).glob('*.wav')))==4
        print('stems ok')
    proc.stdin.close()
    assert proc.wait(timeout=5)==0
