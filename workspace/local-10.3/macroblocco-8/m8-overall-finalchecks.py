"""Sequential corrected harnesses, USB matrix, storage fault/contention and host gates.
Same immutable ISO. Disposable clones only; no production/HID changes.
"""
from pathlib import Path
import os,subprocess,json,time,hashlib,tempfile,signal
ROOT=Path('/home/user/tinymacOS');OUT=Path('/var/tmp/tmc-overall');os.chdir(ROOT)
os.environ.update(TOOLROOT=str(OUT/'tools'),TMC_BUILD=str(OUT/'build'),TMC_FONT=str(ROOT/'assets/type.tfn'),TMC_QA_DIR=str(OUT/'qa'),TMC_STAGE_ISO=str(OUT/'build/tinymacOS-10.2.6-x86_64.iso'),TMC_TEST_ISO=str(OUT/'build/tinymacOS-10.2.6-x86_64.iso'),PYTHONPATH='/usr/local/lib/python3.13/site-packages:'+str(OUT/'python'),LD_LIBRARY_PATH=str(OUT/'tools/usr/lib/x86_64-linux-gnu'),ACCEL='tcg',TMC_SOURCE_COMMIT='271fd2717db40d74e128e6afe444812a58a872cd')
os.environ['PATH']='/usr/bin:/usr/sbin:'+str(OUT/'tools/usr/bin')+':'+str(OUT/'tools/usr/sbin')+':'+os.environ['PATH']
rows=[];iso=Path(os.environ['TMC_STAGE_ISO']);kernel=OUT/'build/kernel.debug'
def digest(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def sources():return {str(p.relative_to(ROOT)):digest(p) for p in sorted(ROOT.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.json','.py','.sh') and '__pycache__' not in p.parts}
before=sources();(OUT/'finalchecks-source-before.json').write_text(json.dumps(before,indent=2)+'\n');art=json.loads((OUT/'artifact.json').read_text());assert all(digest(OUT/'build'/n)==h for n,h in art.items())
def run(name,args,timeout=1800,qa=None,extra=None):
 print('START',name,flush=True);t=time.monotonic();log=OUT/(name+'.log');env=os.environ.copy();env['TMC_QA_DIR']=str(qa or OUT/'qa');env.update(extra or {})
 with log.open('wb') as f:
  p=subprocess.Popen(list(map(str,args)),stdout=f,stderr=subprocess.STDOUT,env=env,start_new_session=True)
  try:code=p.wait(timeout=timeout)
  except subprocess.TimeoutExpired:
   os.killpg(p.pid,signal.SIGTERM)
   try:p.wait(timeout=10)
   except subprocess.TimeoutExpired:os.killpg(p.pid,signal.SIGKILL);p.wait()
   code=124
 row=dict(test=name,args=list(map(str,args)),exit=code,seconds=round(time.monotonic()-t,3),log=log.name,sha256=digest(log),qa=str(qa or OUT/'qa'),environment_overrides=extra or {});rows.append(row);(OUT/'finalchecks-current.json').write_text(json.dumps(dict(scope='Fresh follow-up software gates, not complete61gate/physical acceptance',iso_sha256=art[iso.name],rows=rows),indent=2)+'\n');print(row,flush=True);return code
fixture=json.loads((OUT/'qa/fs2-install-guest-result.json').read_text());assert fixture['passed'];base=Path(fixture['work'])
def installed(name,seed=None):
 source=Path(seed or base);w=Path(tempfile.mkdtemp(prefix='tmc-fs2-install-'+name+'-',dir='/var/tmp'));(w/'target').mkdir();(w/'evidence').mkdir();qa=OUT/('qa-'+name);qa.mkdir(exist_ok=True)
 for leaf in ['system.raw','vars.fd']:subprocess.run(['cp','--reflink=auto','--sparse=always',str(source/'target'/leaf),str(w/'target'/leaf)],check=True)
 (qa/'fs2-install-guest-result.json').write_text(json.dumps({**fixture,'work':str(w),'cloned_from_real_gui_install':str(source),'clone_scope':'Independent disposable clone; not another installation proof'},indent=2)+'\n');return qa
run('fixture-container-corrected',['python3','tests/make-image-container-fixtures.py',OUT/'fixtures'],180)
run('source-lifetime-corrected',['bash','tests/test-image-source-lifetime.sh',OUT/'fixtures'],900)
run('recovery-no-install-final',['python3','tests/recovery_no_install_guest.py'],600)
qa=installed('catalogue-final');run('catalogue-final',['python3','tests/diskutility_catalogue_guest.py'],600,qa)
run('animation-five',['python3','tests/animation_performance_guest.py'],900)
for sample in range(2,6):run('contention-nvme-smp1-repeat'+str(sample),['python3','tests/fs_gate_guest.py',iso,kernel,OUT/'long-fixture'],1200,extra={'TMC_GATE_SMP':'1'})
run('guest-codec-performance',['python3','tests/image_stream_performance_guest.py',iso,OUT/'fixtures/bulk',OUT/'guest-codec-performance.json'],7200)
run('real-seal-host',['bash','tests/test-apfs-real-seal.sh',OUT/'real-sealed',OUT/'build/k-image-codecs.o',OUT/'real-seal-host'],900)
run('real-apple-host',['bash','tests/test-image8-real-apple.sh',OUT/'apple-originals',OUT/'build/k-image-codecs.o','/usr/bin/7z'],900)
for mode in ['live','installed','recovery']:
 for kind,script,corpus in [('fonts','image8_real_apple_guest.py','apple-originals'),('sealed','apfs_real_sealed_guest.py','real-sealed')]:
  args=['python3','tests/'+script,iso,OUT/corpus]
  if mode!='live':
   qa=installed('real-'+kind+'-'+mode);args+=['--'+mode,qa/'fs2-install-guest-result.json']
  run('real-'+kind+'-'+mode,args,2400)
after=sources();changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(OUT/'finalchecks-source-after.json').write_text(json.dumps(after,indent=2)+'\n');(OUT/'finalchecks-source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');assert all(digest(OUT/'build'/n)==h for n,h in art.items());print('SOURCE_CHANGES',changed,flush=True)
raise SystemExit(int(bool(changed) or any(r['exit'] for r in rows)))
