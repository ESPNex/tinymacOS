"""Serialized continuation of current frozen-artifact acceptance checks.
No hardware, release or all-61 acceptance is implied by this runner.
"""
from pathlib import Path
import os,sys,subprocess,time,json,hashlib,gzip
root=Path('/home/user/tinymacOS');scratch=Path('/var/tmp/tmc-close');e=scratch/'evidence';report=Path(__file__).resolve().parent/'evidence-m8-image4-auth';report.mkdir(exist_ok=True)
env={**os.environ,'PATH':'/usr/sbin:'+os.environ['PATH'],'PYTHONPATH':str(root/'tests')+':/var/tmp/tmc-close/python','TMC_IMAGE4_CORPUS':str(scratch/'corpus'),'TMC_BUILD':str(scratch/'fixed-index'),'TMC_FONT':str(root/'assets/type.tfn'),'OVMF_DIR':'/usr/share/OVMF','TMC_QA_DIR':str(e/'installed'),'TMC_STAGE_ISO':str(scratch/'fixed-index/tinymacOS-10.2.6-x86_64.iso'),'TOOLROOT':'/'}
env.pop('TMC_IMAGE4_WORK',None)
iso=env['TMC_STAGE_ISO'];fixture=e/'installed/fs2-install-guest-result.json';rows=[]
def persist():
 for p in e.iterdir():
  if p.is_file() and p.suffix in ('.json','.log'):
   (report/(p.name+('.gz' if p.suffix=='.log' else ''))).write_bytes(gzip.compress(p.read_bytes(),mtime=0) if p.suffix=='.log' else p.read_bytes())
 for directory in [scratch/'host-current-index',scratch/'manager-switch',e/'installed']:
  if directory.exists():
   target=report/directory.name;target.mkdir(exist_ok=True)
   for p in directory.iterdir():
    if p.is_file() and p.suffix in ('.json','.jsonl','.log'):
     (target/(p.name+('.gz' if p.suffix=='.log' else ''))).write_bytes(gzip.compress(p.read_bytes(),mtime=0) if p.suffix=='.log' else p.read_bytes())
 for name in ['frozen-sources-index.json','build-fixed-index.log']:
  p=scratch/name
  if p.exists():(report/(name+'.gz')).write_bytes(gzip.compress(p.read_bytes(),mtime=0))
 (report/'sequential-status.json').write_text(json.dumps(dict(scope=__doc__,stages=rows,all_61_accepted=False,release=False),indent=2)+'\n')
def run(name,args,extra=None,requires_fixture=False):
 row=dict(stage=name,status='RUNNING',command=args);rows.append(row);persist();print('START',name,flush=True)
 if requires_fixture and (not fixture.is_file() or not json.loads(fixture.read_text()).get('passed')):
  row.update(status='BLOCKED',reason='Fresh GUI installed fixture did not pass');persist();return
 begin=time.monotonic();log=e/(name+'.log')
 with log.open('wb') as f:code=subprocess.run(args,cwd=root,env={**env,**(extra or {})},stdout=f,stderr=subprocess.STDOUT).returncode
 row.update(status='PASS' if code==0 else 'FAIL',exit=code,seconds=round(time.monotonic()-begin,3),log=log.name,log_sha256=hashlib.sha256(log.read_bytes()).hexdigest());persist();print(row['status'],name,'exit='+str(code),flush=True)
run('host-current-index',['bash','tests/test-m8-implemented.sh',str(scratch/'host-current-index'),str(scratch/'fixtures')])
# Repeat both sides here on the same harness; historical contaminated samples
# and the older 4ecb87 ISO are explicitly NOT used for speedup calculations.
run('codec-before-isolated',['python3',str(scratch/'codec-comparison-n5.py'),str(scratch/'baseline/tinymacOS-10.2.6-x86_64.iso'),str(scratch/'fixtures/bulk'),str(e/'codec-before-isolated.json')],{'TMC_BUILD':str(scratch/'baseline')})
run('codec-after-index',['python3',str(scratch/'codec-comparison-n5.py'),iso,str(scratch/'fixtures/bulk'),str(e/'codec-after-index.json')])
run('fs2-install-index',['python3',str(Path(__file__).resolve().parent/'m8-run-fs2-install-adapter.py')])
run('image4-installed-index',['python3','tests/image4_guest.py',iso,env['TMC_IMAGE4_CORPUS'],str(e/'image4-installed-index.json'),'--installed',str(fixture)],requires_fixture=True)
run('image4-recovery-index',['python3','tests/image4_guest.py',iso,env['TMC_IMAGE4_CORPUS'],str(e/'image4-recovery-index.json'),'--recovery',str(fixture)],requires_fixture=True)
frozen=json.loads((scratch/'frozen-sources-index.json').read_text());changed=[n for n,h in frozen.items() if not (root/n).is_file() or hashlib.sha256((root/n).read_bytes()).hexdigest()!=h]
(e/'sequential-source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');persist()
raise SystemExit(1 if changed or any(r['status']!='PASS' for r in rows) else 0)
