"""Compact, non-image evidence only. Can snapshot running or finished repair."""
from pathlib import Path
import json,gzip,hashlib,subprocess
src=Path('/var/tmp/tmc-m8-repair');dst=Path('/home/user/workspace/local-10.3/macroblocco-8/evidence-m8-cache-repair');dst.mkdir(exist_ok=True)
def put(name,data):
 p=dst/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(data)
def copy(p,name=None):
 if p.is_file():put(name or p.name,p.read_bytes())
for name in ['current.json','supplemental.json','artifact.json','source-changes.json','supplemental-source-changes.json','raw-cache-o2.sh','runner-original-stale-apfs-fixture.py','apfs-fixture-input-analysis.json','basesystem-info.json','basesystem-validation.json']:
 copy(src/name)
for name in ['source-before.json','source-after.json']:
 p=src/name
 if p.exists():put(name+'.gz',gzip.compress(p.read_bytes(),mtime=0))
for p in src.glob('*.log'):put(p.name+'.gz',gzip.compress(p.read_bytes(),mtime=0))
for p in (src/'harness-missing-path').glob('*.log'):put('harness-failure/'+p.name+'.gz',gzip.compress(p.read_bytes(),mtime=0))
copy(src/'harness-missing-path/current.json','harness-failure/current.json')
for p in (src/'host58').glob('*'):
 if p.is_file():
  if p.suffix=='.log':put('host58/'+p.name+'.gz',gzip.compress(p.read_bytes(),mtime=0))
  elif p.suffix=='.json':put('host58/'+p.name+('.gz' if p.name.startswith('sources-') else ''),gzip.compress(p.read_bytes(),mtime=0) if p.name.startswith('sources-') else p.read_bytes())
for p in src.glob('*.log'):
 text=p.read_text(errors='replace')
 if 'WORK ' not in text:continue
 work=Path(text.split('WORK ',1)[1].splitlines()[0]);r=work/'result.json'
 if r.exists():copy(r,'guest/'+p.stem+'-result.json')
put('baseline.json',(json.dumps(dict(scope='Measured host backing-I/O counters; not guest timing. Old binary built before storage cache edit, same journal fixture and 8192-byte file-read workload.',file_bytes=70123,before=dict(calls=141,bytes=9240576),after=dict(calls=4,bytes=262144),extra_cache_bytes_per_attachment=196608,fixture='/var/tmp/tmc-m8-apple-next/journal-fixtures/journal-partial-overlap.img',fixture_sha256=hashlib.sha256(Path('/var/tmp/tmc-m8-apple-next/journal-fixtures/journal-partial-overlap.img').read_bytes()).hexdigest()),indent=2)+'\n').encode())
root=Path('/home/user/tinymacOS')
for args,name in [(['gcc','--version'],'compiler.txt'),(['git','--git-dir=/var/tmp/tmc-m8-authorized-git','--work-tree=/home/user','diff','c36a3927ddb070a0b518b4858aab9ae50d6b7a49','--','fs/images.c','tests/image8_manager_host.c','tests/test-m8-implemented.sh'],'tracked-repair.diff')]:
 r=subprocess.run(args,cwd=root,stdout=subprocess.PIPE,stderr=subprocess.STDOUT);put(name+'.gz',gzip.compress(r.stdout,mtime=0))
 old=dst/name
 if old.exists():old.unlink()
manifest=[dict(path=str(p.relative_to(dst)),bytes=p.stat().st_size,sha256=hashlib.sha256(p.read_bytes()).hexdigest()) for p in sorted(dst.rglob('*')) if p.is_file() and p.name!='manifest.json']
put('manifest.json',(json.dumps(dict(files=manifest,total_bytes=sum(r['bytes'] for r in manifest)),indent=2)+'\n').encode());print(len(manifest),'files',sum(r['bytes'] for r in manifest),'bytes')
