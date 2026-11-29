"""Sequential corrected-input APFS full reruns and extra cache regressions.
Run only after m8-repair-runner.py exits, never concurrently with its VM.
"""
from pathlib import Path
import os,subprocess,json,time,hashlib
root=Path('/home/user/tinymacOS');out=Path('/var/tmp/tmc-m8-repair');os.chdir(root)
os.environ.update(TOOLROOT='/var/tmp/tmc-perimetro/toolroot',TMC_BUILD=str(out/'build'),TMC_FONT=str(root/'assets/type.tfn'),PYTHONPATH='/usr/local/lib/python3.13/site-packages:/var/tmp/tmc-perimetro/python/lib/python3.13/site-packages',LD_LIBRARY_PATH='/var/tmp/tmc-perimetro/toolroot/usr/lib/x86_64-linux-gnu')
os.environ['PATH']='/usr/bin:/usr/sbin:/var/tmp/tmc-perimetro/toolroot/usr/bin:/var/tmp/tmc-perimetro/toolroot/usr/sbin:'+os.environ['PATH']
rows=[]
def run(name,args,timeout=1200):
 print('START',name,flush=True);t=time.monotonic();log=out/(name+'.log')
 with log.open('wb') as f:
  try:code=subprocess.run(args,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
  except subprocess.TimeoutExpired:code=124
 row=dict(test=name,exit=code,seconds=round(time.monotonic()-t,3),log=log.name,sha256=hashlib.sha256(log.read_bytes()).hexdigest());rows.append(row);(out/'supplemental.json').write_text(json.dumps(rows,indent=2)+'\n');print(row,flush=True)
 if code:raise SystemExit(code)
iso=out/'build/tinymacOS-10.2.6-x86_64.iso'
run('apfs-regenerate',['python3','tests/make-apfs-advanced-fixtures.py',str(out/'apfs-fixtures')])
for mode in ['live','recovery']:
 run('apfs-'+mode+'-regenerated',['python3','tests/apfs_advanced_guest.py',str(iso),str(out/'apfs-fixtures')]+(['--recovery'] if mode=='recovery' else []),2400)
run('apple-fonts-host',['bash','tests/test-image8-real-apple.sh','/var/tmp/tmc-m8-green/apple-originals',str(out/'build/k-image-codecs.o'),'/var/tmp/tmc-m8-green/tools/prefix/usr/lib/7zip/7z'])
run('apple-fonts-live',['python3','tests/image8_real_apple_guest.py',str(iso),'/var/tmp/tmc-m8-green/apple-originals'],2400)
# Same raw working-set regression at O2; record the exact shell adapter.
s=(root/'tests/test-image8-raw-cache.sh').read_text().replace('cd "$(dirname "$0")/.."','cd /home/user/tinymacOS').replace('gcc -O1 ','gcc -O2 ');(out/'raw-cache-o2.sh').write_text(s)
run('raw-cache-o2',['bash',str(out/'raw-cache-o2.sh')])
run('m0-final',['python3','tests/test-m0.py'])
after={str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(root.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.py','.sh','.json') and '__pycache__' not in p.parts};(out/'source-after.json').write_text(json.dumps(after,indent=2)+'\n');before=json.loads((out/'source-before.json').read_text());changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(out/'supplemental-source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');assert not changed,changed
artifacts=json.loads((out/'artifact.json').read_text());assert all(hashlib.sha256((out/'build'/name).read_bytes()).hexdigest()==h for name,h in artifacts.items())
print('PASS corrected-input supplement; source/artifact hashes unchanged. Main stale-input attempts remain FAIL receipts. Not full M8.',flush=True)
