"""Build the offline HK 3.4 beta 25 catalogue from the Workshop archive."""
import base64, hashlib, json, sys, zipfile
from pathlib import Path
source = Path(sys.argv[1])
if hashlib.sha256(source.read_bytes()).hexdigest() != 'c150cfed0c557ecf0724ca7f84b615fa29874cc46d601fc42edd3195f32d725c':
    raise ValueError('unexpected Workshop pack')
rows = []
with zipfile.ZipFile(source) as z:
    for path in z.namelist():
        if not path.endswith('.aif'): continue
        raw = z.read(path)
        offset = raw.index(b'APPL')
        end = offset + 8 + int.from_bytes(raw[offset+4:offset+8], 'big')
        patch = json.JSONDecoder().raw_decode(raw[offset+12:end].decode())[0]
        rows.append(dict(id=path, engine=path.split('/')[1], name=Path(path).stem,
                         size=len(raw), patch=patch, data=base64.b64encode(raw).decode()))
assert len(rows)==500
print(len(set(r['engine'] for r in rows)),sum(r['size'] for r in rows))
Path(__file__).with_name('presets.json').write_text(json.dumps(rows,separators=(',',':')))
