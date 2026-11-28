from pathlib import Path
import os,select,subprocess,json,time,shutil,tempfile,sys
b=Path('/var/tmp/tmc-m8-perf-apple');root=Path('/home/user/tinymacOS')
try:
 fd=os.pidfd_open(2262767);print('Waiting for baseline; no concurrent guests/compiles during timing',flush=True);select.select([fd],[],[]);os.close(fd)
except ProcessLookupError:pass
print('BASELINE PROCESS FINISHED',flush=True)
rows=[]
def run(name,args,env=None,timeout=1800):
 start=time.monotonic()
 with (b/(name+'.log')).open('wb') as f:
  try:r=subprocess.run(args,cwd=root,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
  except subprocess.TimeoutExpired:r=124
 rows.append(dict(test=name,exit=r,seconds=round(time.monotonic()-start,3)));print(rows[-1],flush=True);(b/'after-baseline-results.json').write_text(json.dumps(rows,indent=2)+'\n');return r
for mode in ['live','recovery']:
 run('appledouble-'+mode,['python3','tests/image8_appledouble_guest.py',str(b/'build/tinymacOS-10.2.6-x86_64.iso'),str(b/'manager')]+(['--recovery'] if mode=='recovery' else []))
# Clone only the stopped disposable target, not user data or screenshots.
f=json.loads((b/'install-qa/fs2-install-guest-result.json').read_text());assert f['passed'];old=Path(f['work']);w=Path(tempfile.mkdtemp(prefix='tmc-fs2-install-batched-ui-',dir='/var/tmp'));shutil.copytree(old/'target',w/'target');(w/'evidence').mkdir();qa=b/'ui-qa';qa.mkdir(exist_ok=True);f.update(original_work=str(old),work=str(w),host_cloned_stopped_disposable_target=True);(qa/'fs2-install-guest-result.json').write_text(json.dumps(f,indent=2)+'\n')
seed=dict(passed=False,work=str(w),iso_sha256=f['iso_sha256'],host_appended_ui_stress_fixture=True,scope='SEED PROVENANCE ONLY, not a UI result: cloned optimized benchmark fixture after real GUI installation and independent append-stress; benchmark passed and large.txt SHA verified')
(qa/'fs2-backup-ui-result.json').write_text(json.dumps(seed,indent=2)+'\n');(b/'ui-seed-provenance.json').write_text(json.dumps(seed,indent=2)+'\n')
env={**os.environ,'TMC_QA_DIR':str(qa),'TMC_STAGE_ISO':str(b/'build/tinymacOS-10.2.6-x86_64.iso'),'TMC_REUSE_UI_STRESS':'1'}
run('full-ui-backup',['python3','tests/fs2_backup_ui_guest.py'],env)
run('chooser-roundtrip',['python3','tests/filepanel_roundtrip_guest.py',str(qa/'fs2-install-guest-result.json')],env)
print('FINISHED; full M8 still open',flush=True)
raise SystemExit(int(any(r['exit'] for r in rows)))
