"""Sequential fresh-artifact repair acceptance; no concurrent host/VM loads.
Full logs and VM media stay external. Never upgrades this to full M8 acceptance.
"""
from pathlib import Path
import subprocess,os,json,time,hashlib
root=Path('/home/user/tinymacOS');out=Path('/var/tmp/tmc-m8-repair');out.mkdir(exist_ok=True)
os.chdir(root)
os.environ.update(TOOLROOT='/var/tmp/tmc-perimetro/toolroot',TMC_BUILD=str(out/'build'),TMC_FONT=str(root/'assets/type.tfn'),PYTHONPATH='/usr/local/lib/python3.13/site-packages:/var/tmp/tmc-perimetro/python/lib/python3.13/site-packages',TMC_LZBITMAP_CORPUS='/var/tmp/tmc-m8-final/libzbitmap-upstream/test/files')
os.environ['PATH']='/usr/bin:/usr/sbin:/var/tmp/tmc-perimetro/toolroot/usr/bin:/var/tmp/tmc-perimetro/toolroot/usr/sbin:'+os.environ['PATH']
os.environ['LD_LIBRARY_PATH']='/var/tmp/tmc-perimetro/toolroot/usr/lib/x86_64-linux-gnu'+(':'+os.environ['LD_LIBRARY_PATH'] if os.environ.get('LD_LIBRARY_PATH') else '')
for tool in ['mcopy','mkfs.fat','qemu-system-x86_64']:
 import shutil
 if not shutil.which(tool):raise SystemExit('Missing required tool: '+tool)
rows=[]
def sources():
 return {str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(root.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.py','.sh','.json') and '__pycache__' not in p.parts}
before=sources();(out/'source-before.json').write_text(json.dumps(before,indent=2)+'\n')
def run(name,args,timeout):
 t=time.monotonic();log=out/(name+'.log');print('START',name,flush=True)
 with log.open('wb') as f:
  try:code=subprocess.run(args,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
  except subprocess.TimeoutExpired:code=124
 row=dict(test=name,exit=code,seconds=round(time.monotonic()-t,3),log=log.name,sha256=hashlib.sha256(log.read_bytes()).hexdigest());rows.append(row)
 (out/'current.json').write_text(json.dumps(dict(scope='Fresh source-cache repair HOST/live/optical Recovery subset; NOT full M8',rows=rows),indent=2)+'\n');print(row,flush=True)
 return code
if run('build',['bash','build.sh'],600):raise SystemExit(1)
iso=out/'build/tinymacOS-10.2.6-x86_64.iso'
(out/'artifact.json').write_text(json.dumps({p:hashlib.sha256((out/'build'/p).read_bytes()).hexdigest() for p in ['tinymacOS-10.2.6-x86_64.iso','KernelCache','RecoveryKernel.elf','BOOTX64.EFI']},indent=2)+'\n')
for mode in ['live','recovery']:
 run('hfs-'+mode,['python3','tests/hfs_advanced_guest.py',str(iso),'/var/tmp/tmc-m8-apple-next']+(['--recovery'] if mode=='recovery' else []),2400)
for mode in ['live','recovery']:
 run('fusion-'+mode,['python3','tests/apfs_fusion_guest.py',str(iso),'/var/tmp/tmc-m8-fusion-seal/fixtures']+(['--recovery'] if mode=='recovery' else []),2400)
run('host58',['bash','tests/test-m8-implemented.sh',str(out/'host58'),'/var/tmp/tmc-m8-perf-apple/manager'],7200)
run('apfs-fixtures',['python3','tests/make-apfs-advanced-fixtures.py',str(out/'apfs-fixtures')],60)
for mode in ['live','recovery']:
 run('apfs-'+mode,['python3','tests/apfs_advanced_guest.py',str(iso),str(out/'apfs-fixtures')]+(['--recovery'] if mode=='recovery' else []),2400)
for mode in ['live','recovery']:
 run('authentic-sealed-'+mode,['python3','/var/tmp/tmc-m8-fusion-seal/authentic-sealed-guest.py',str(iso),'/var/tmp/tmc-m8-fusion-seal']+(['--recovery'] if mode=='recovery' else []),2400)
after=sources();changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(out/'source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');print('SOURCE_CHANGES',changed,flush=True)
raise SystemExit(int(bool(changed) or any(r['exit'] for r in rows)))
