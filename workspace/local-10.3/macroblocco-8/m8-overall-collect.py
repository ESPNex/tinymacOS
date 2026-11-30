"""Compact truthful non-image receipts, never payloads, fonts or media.
Run at a checkpoint or completion; current RUNNING/FAIL states stay explicit.
"""
from pathlib import Path
import hashlib,json,gzip,re,shutil
SRC=Path('/var/tmp/tmc-overall');DST=Path('/home/user/workspace/local-10.3/macroblocco-8/evidence-m8-overall');DST.mkdir(exist_ok=True)
manifest={};works=set()
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def discover(obj):
 if isinstance(obj,dict):
  for k,v in obj.items():
   if k in ['work','cloned_from_real_gui_install'] and isinstance(v,str) and v.startswith('/var/tmp/'):works.add(Path(v))
   discover(v)
 elif isinstance(obj,list):
  for v in obj:discover(v)
def put(p,rel):
 data=p.read_bytes();assert len(data)<12_000_000,(str(p),len(data));dest=DST/rel;dest.parent.mkdir(parents=True,exist_ok=True)
 if p.suffix=='.log':dest=dest.with_suffix(dest.suffix+'.gz');data=gzip.compress(data,compresslevel=9,mtime=0)
 dest.write_bytes(data);manifest[str(dest.relative_to(DST))]=dict(bytes=len(data),sha256=hashlib.sha256(data).hexdigest(),source=str(p),source_sha256=digest(p))
 if p.suffix=='.json':discover(json.loads(p.read_text()))
for p in sorted(SRC.rglob('*.json')):
 if any(x in p.relative_to(SRC).parts for x in ['build','tools','repo.git','python','fixtures','usb-helper-check']):continue
 try:put(p,p.relative_to(SRC))
 except (ValueError,AssertionError) as e:print('NOT COPIED',p,e)
for p in sorted(SRC.glob('*.log')):
 put(p,p.name)
 for value in re.findall(r'(?:WORK |/var/tmp/)(tmc-[\w.-]+)',p.read_text(errors='replace')):works.add(Path('/var/tmp')/value)
for sub in ['host59','codec-performance','real-seal-host','real-sealed']:
 for p in sorted((SRC/sub).glob('*.log')):put(p,Path(sub)/p.name)
for w in sorted(works):
 for p in [w/'result.json',*sorted((w/'evidence').glob('*.txt'))]:
  if p.is_file():put(p,Path('guest-work')/w.name/p.name)
# Preserve the explicit independent reference commands/provenance, not Apple data.
for name in ['independent-reference.log']:
 p=SRC/'real-sealed'/name
 if p.is_file():put(p,Path('real-sealed')/name)
(DST/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');assert sum(p.stat().st_size for p in DST.rglob('*') if p.is_file())<20_000_000
assert all(digest(DST/name)==row['sha256'] for name,row in manifest.items());print('VERIFIED',len(manifest),'files',sum(p.stat().st_size for p in DST.rglob('*') if p.is_file()),'bytes')
