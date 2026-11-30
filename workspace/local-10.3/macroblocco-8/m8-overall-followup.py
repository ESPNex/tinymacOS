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
before=sources();(OUT/'followup-source-before.json').write_text(json.dumps(before,indent=2)+'\n');art=json.loads((OUT/'artifact.json').read_text());assert all(digest(OUT/'build'/n)==h for n,h in art.items())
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
 row=dict(test=name,args=list(map(str,args)),exit=code,seconds=round(time.monotonic()-t,3),log=log.name,sha256=digest(log),qa=str(qa or OUT/'qa'),environment_overrides=extra or {});rows.append(row);(OUT/'followup-current.json').write_text(json.dumps(dict(scope='Fresh follow-up software gates, not complete61gate/physical acceptance',iso_sha256=art[iso.name],rows=rows),indent=2)+'\n');print(row,flush=True);return code
fixture=json.loads((OUT/'qa/fs2-install-guest-result.json').read_text());assert fixture['passed'];base=Path(fixture['work'])
def installed(name,seed=None):
 source=Path(seed or base);w=Path(tempfile.mkdtemp(prefix='tmc-fs2-install-'+name+'-',dir='/var/tmp'));(w/'target').mkdir();(w/'evidence').mkdir();qa=OUT/('qa-'+name);qa.mkdir(exist_ok=True)
 for leaf in ['system.raw','vars.fd']:subprocess.run(['cp','--reflink=auto','--sparse=always',str(source/'target'/leaf),str(w/'target'/leaf)],check=True)
 (qa/'fs2-install-guest-result.json').write_text(json.dumps({**fixture,'work':str(w),'cloned_from_real_gui_install':str(source),'clone_scope':'Independent disposable clone; not another installation proof'},indent=2)+'\n');return qa
for name,script in [('finder-corrected','finder_transfers_guest.py'),('catalogue-corrected','diskutility_catalogue_guest.py'),('export-corrected','volume_export_guest.py')]:run(name,['python3','tests/'+script],2400,installed(name))
seed=json.loads((OUT/'qa-backup-ui/fs2-install-guest-result.json').read_text())['work'];qa=installed('filepanel-corrected',seed);run('filepanel-corrected',['python3','tests/filepanel_roundtrip_guest.py',qa/'fs2-install-guest-result.json'],900,qa)
run('install-4kn-corrected',['python3','tests/native4k_install_guest.py'],1800)
run('recovery-no-install-corrected',['python3','tests/recovery_no_install_guest.py'],600)
run('usb-filesystems',['python3','tests/usb_filesystem_matrix_guest.py',iso,OUT/'usb-filesystems'],5400)
for controller in ['xhci','ehci']:run('usb8-'+controller,['python3','tests/usb8_storage_guest.py',iso,controller],900)
fixtures=OUT/'fixtures';fixtures.mkdir(exist_ok=True);(fixtures/'source').mkdir(exist_ok=True);(fixtures/'source/proof.txt').write_text('IMAGE8_ISO_CONTENT\n')
run('fixture-iso',['xorriso','-as','mkisofs','-quiet','-o',fixtures/'test.iso',fixtures/'source'],120)
run('fixture-manager',['python3','tests/make-image8-manager-fixtures.py',fixtures],180)
run('fixture-container',['python3','tests/make-image-container-fixtures.py',fixtures],180)
run('fixture-bulk',['python3','tests/make-image-stream-volume.py',fixtures/'bulk'],300)
run('fixture-contention',['python3','tests/make-fs-gate-fixture.py',OUT/'long-fixture'],300)
for smp in [1,2]:
 for controller in ['nvme','xhci','ehci']:
  args=['python3','tests/fs_gate_guest.py',iso,kernel,OUT/'long-fixture']+([] if controller=='nvme' else [controller]);run(f'contention-{controller}-smp{smp}',args,1200,extra={'TMC_GATE_SMP':str(smp)})
for transport in ['nvme','ahci']:run('native-fault-'+transport,['python3','tests/native_storage_fault_guest.py',iso,kernel,fixtures,transport],600)
for transport in ['xhci','ehci']:
 for cancel in [False,True]:run('usb-fault-'+transport+('-cancel' if cancel else '-timeout'),['python3','tests/usb_executor_fault_guest.py',iso,kernel,fixtures,transport]+(['--cancel-unplug'] if cancel else []),600)
run('codec-performance',['bash','tests/test-image-stream-performance.sh',OUT/'codec-performance'],1200)
run('host59',['bash','tests/test-m8-implemented.sh',OUT/'host59',fixtures],7200)
after=sources();changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(OUT/'followup-source-after.json').write_text(json.dumps(after,indent=2)+'\n');(OUT/'followup-source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');assert all(digest(OUT/'build'/n)==h for n,h in art.items());print('SOURCE_CHANGES',changed,flush=True)
raise SystemExit(int(bool(changed) or any(r['exit'] for r in rows)))
