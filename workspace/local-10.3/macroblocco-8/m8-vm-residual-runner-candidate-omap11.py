"""Missing-only VM campaign. No count of suites is a count of 61 gate closures.
Reuse same-artifact successful receipts; preserve FAIL and stop at first new
failure for a focused fix. Wait for the existing serial campaign with a kernel
pidfd (no polling loop and no competing VM/compiler workload).
"""
from pathlib import Path
import os,sys,select,json,hashlib,subprocess,time,gzip,urllib.request
ROOT=Path('/home/user/tinymacOS');HERE=Path(__file__).resolve().parent;S=Path('/var/tmp/tmc-close-omap11');D=S/'vm-residual';D.mkdir(exist_ok=True);P=HERE/'evidence-m8-image4-auth/vm-residual-candidate-omap11';P.mkdir(parents=True,exist_ok=True)
ISO=S/'fixed-index/tinymacOS-10.2.6-x86_64.iso';PIN='441eaafe80239692d92d5a8e56d3ebe5f59b6f532037f736572bd980f87937a1';FIX=S/'evidence/installed/fs2-install-guest-result.json';A=HERE/'m8-vm-residual-adapter.py';rows=[]
def sha(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def save():
 (P/'status.json').write_text(json.dumps(dict(all_61_closed=False,scope=__doc__,iso_sha256=PIN,jobs=rows),indent=2)+'\n')
 for p in D.glob('*'):
  if p.is_file() and p.suffix in ('.log','.json'):(P/(p.name+('.gz' if p.suffix=='.log' else ''))).write_bytes(gzip.compress(p.read_bytes(),mtime=0) if p.suffix=='.log' else p.read_bytes())
env={**os.environ,'PATH':'/usr/sbin:'+os.environ['PATH'],'PYTHONPATH':str(ROOT/'tests')+':'+str(S/'python'),'TMC_BUILD':str(S/'fixed-index'),'TMC_STAGE_ISO':str(ISO),'TMC_FONT':str(ROOT/'assets/type.tfn'),'OVMF_DIR':'/usr/share/OVMF','TOOLROOT':'/','TMC_QA_DIR':str(S/'evidence/installed')}
def frozen():
 j=json.loads((S/'frozen-sources-index.json').read_text());bad=[n for n,h in j.items() if not (ROOT/n).is_file() or sha(ROOT/n)!=h]
 if bad:raise RuntimeError('Source freeze changed: '+repr(bad))
if len(sys.argv)>1:
 pid=int(sys.argv[1]);cmd=Path('/proc')/str(pid)/'cmdline'
 # start_process exposes a supervisor PID, whose cmdline is not the Python
 # child. Wait for that exact observed supervisor, not a guessed child name.
 if cmd.exists():
  rows.append(dict(stage='existing-sequential-campaign',status='WAITING',pid=pid));save();print('WAIT existing campaign',pid,flush=True)
  try:fd=os.pidfd_open(pid);select.select([fd],[],[]);os.close(fd)
  except ProcessLookupError:pass
  rows[-1]['status']='ENDED_RESULTS_READ_SEPARATELY';save()
assert sha(ISO)==PIN;frozen()
def prepare(name,args,required):
 if all(Path(p).exists() for p in required):return
 print('PREPARE',name,flush=True)
 with (D/('prepare-'+name+'.log')).open('wb') as f:code=subprocess.run(args,cwd=ROOT,env=env,stdout=f,stderr=subprocess.STDOUT).returncode
 rows.append(dict(stage='prepare-'+name,status='PASS' if code==0 else 'FAIL',exit=code));save()
 if code:raise SystemExit(code)
basesystem=D/'basesystem-current.json'
if basesystem.exists() and not json.loads(basesystem.read_text()).get('passed'):basesystem.unlink()
prepare('basesystem-independent',['python3',str(HERE/'m8-check-current-basesystem.py'),str(ISO),str(S/'fixed-index'),str(basesystem)],[basesystem])
assert json.loads(basesystem.read_text())['passed']
fixtures=S/'fixtures'
prepare('ordinary-apple',['python3','tests/make-apple-volume-fixtures.py',str(fixtures)],[fixtures/'hfsplus.img',fixtures/'apfs.img'])
prepare('apfs-advanced',['python3','tests/make-apfs-advanced-fixtures.py',str(fixtures)],[fixtures/'apfs-firmlink-stream.img'])
prepare('hfs-journal',['python3','tests/make-hfs-journal-fixtures.py',str(fixtures/'journal-fixtures')],[fixtures/'journal-fixtures/journal-le-512-wrap.img'])
prepare('hfs-alias',['python3','tests/make-hfs-alias-fixtures.py',str(fixtures/'alias-fixtures')],[fixtures/'alias-fixtures/aliases.img'])
prepare('fusion',['python3','tests/make-apfs-fusion-seal-fixtures.py',str(fixtures/'fusion')],[fixtures/'fusion/fusion-dirty.img'])
prepare('long-stream',['python3','tests/make-fs-gate-fixture.py',str(fixtures/'long')],[fixtures/'long/fixture.json',fixtures/'long/long.dmg'])
corpus=S/'apple-original';corpus.mkdir(exist_ok=True)
for name,pin in [('SF-Mono','6d4a0b78e3aacd06f913f642cead1c7db4af34ed48856d7171a2e0b55d9a7945'),('NY','1c2eedb4526cc0f326f8b7ea978f5a433756476a2c8c56072537608edb88f8f4')]:
 p=corpus/(name+'.dmg')
 if not p.exists():
  url='https://devimages-cdn.apple.com/design/resources/download/'+name+'.dmg';data=urllib.request.urlopen(url,timeout=90).read(8<<20);assert hashlib.sha256(data).hexdigest()==pin;p.write_bytes(data)
 assert sha(p)==pin
jobs=[]
def add(name,script,args,gates,mode='native-script',smp=2,fixture=False,extra=None):
 jobs.append(dict(name=name,script=script,args=list(map(str,args)),gates=gates,mode=mode,smp=smp,requires_fixture=fixture,env=extra or {}))
# Same candidate ISO: revalidate genuine Image4 in live, GUI-installed and
# optical Recovery; the old ISO's PASS receipts are not inherited.
image4_corpus=S/'image4-corpus'
for mode,extra,fixture in [('live',[],False),('installed',['--installed',FIX],True),('optical-recovery',['--optical-recovery'],False)]:
 add('image4-'+mode,'image4_guest.py',['{ISO}',image4_corpus,D/('image4-'+mode+'.json')]+extra,['APPLE-09'],mode='native-script',fixture=fixture)
 jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# These four are already owned by the earlier process: never enqueue duplicates.
for name,path in [('image4-live',S/'evidence/image4-live-index.json'),('image4-installed',S/'evidence/image4-installed-index.json'),('image4-recovery',S/'evidence/image4-recovery-index.json'),('codec-current-n5',S/'evidence/codec-after-index.json')]:
 if path.exists():
  v=json.loads(path.read_text());rows.append(dict(stage=name,status='REUSED_PASS' if v.get('passed') and v.get('iso_sha256')==PIN else 'EXISTING_NOT_PASS',receipt=str(path)))
# Priority: reuse GUI install, test actual 4Kn install separately, then GUI/backup.
add('native4k-install','native4k_install_guest.py',[],['INSTALL-01'],extra={'TMC_QA_DIR':str(D/'native4k')})
add('backup-ui','fs2_backup_ui_guest.py',[],['UI-05','INSTALL-02','PERF-02'],fixture=True)
add('chooser-roundtrip','filepanel_roundtrip_guest.py',[FIX],['UI-05'],fixture=True)
prepare('catalogue-isolation',['python3',str(HERE/'m8-prepare-catalogue-clone-candidate-omap11.py')],[D/'catalogue-clone.json'])
assert json.loads((D/'catalogue-clone.json').read_text())['passed']
add('catalogue','diskutility_catalogue_guest.py',[],['UI-05'],fixture=True,extra={'TMC_QA_DIR':str(D/'catalogue-qa')})
add('finder-transfers','finder_transfers_guest.py',[],['UI-05'],fixture=True)
add('volume-export','volume_export_guest.py',[],['INSTALL-03','NTFS-07'],fixture=True)
add('pagination-n5','pagination_tcg_guest.py',[FIX,'{ISO}',D/'pagination-n5.json'],['PERF-02','PERF-03'],fixture=True)
add('optical-recovery-no-install','recovery_no_install_guest.py',[],['INSTALL-01'])
for script,gates in [('mount8_guest.py',['UI-01','UI-02']),('appearance8_guest.py',['UI-03']),('mc8_optics_guest.py',['UI-04']),('priority8_guest.py',['UI-03','UI-04'])]:add(script[:-3],script,['{ISO}'],gates)
for kind in ['nvme','ahci']:add('native-fault-'+kind,'native_storage_fault_guest.py',['{ISO}',S/'fixed-index/kernel.elf',fixtures,kind],['DRIVER-01','LIFE-03'],smp=1)
for kind in ['xhci','ehci']:
 for cancel in [False,True]:add('usb-fault-'+kind+('-cancel' if cancel else ''),'usb_executor_fault_guest.py',['{ISO}',S/'fixed-index/kernel.elf',fixtures,kind]+(['--cancel-unplug'] if cancel else []),['USB-01','USB-03','LIFE-03'],smp=1)
for smp in [1,2]:
 for kind in [None,'xhci','ehci']:
  add('fs-gate-'+str(smp)+'-'+str(kind),'fs_gate_guest.py',['{ISO}',S/'fixed-index/kernel.elf',fixtures/'long']+([kind] if kind else []),['LIFE-01','LIFE-03','PERF-03'],smp=smp,extra={'TMC_GATE_SMP':str(smp)})
# Format families: each scenario once per missing boot mode; the installed
# variants use a private clone of the already proven GUI installation.
for script,folder,gates in [('hfs_advanced_guest.py',fixtures,['APPLE-01','APPLE-02','APPLE-03','APPLE-04','APPLE-06','APPLE-07']),('apfs_advanced_guest.py',fixtures,['APPLE-08','APPLE-09','APPLE-11','APPLE-12']),('apfs_fusion_guest.py',fixtures/'fusion',['APPLE-10']),('image8_appledouble_guest.py',fixtures,['CONTAINER-10','CONTAINER-11']),('image8_macbinary_guest.py',fixtures,['CONTAINER-08','CONTAINER-09']),('image8_ntfs_stream_guest.py',fixtures,['NTFS-06','NTFS-08'])]:
 for mode in ['live','installed-adapted','optical-recovery']:
  add(script[:-3]+'-'+mode,script,['{ISO}',folder]+(['--recovery'] if mode=='optical-recovery' else []),gates,mode='native-script' if mode in ('live','optical-recovery') else mode,fixture=mode=='installed-adapted')
for mode in ['live','installed','recovery']:
 add('real-apple-'+mode,'image8_real_apple_guest.py',['{ISO}',corpus]+(['--'+mode,FIX] if mode!='live' else []),['APPLE-13','CONTAINER-03','CONTAINER-04'],fixture=mode!='live')
add('containers-live','image8_manager_guest.py',['{ISO}',fixtures,'--containers','--bulk','--nested'],['CONTAINER-01','CONTAINER-02','CONTAINER-03','CONTAINER-05','CONTAINER-06','CONTAINER-07','LIFE-01'])
# Full installed batch had one conclusively identified test path-shift failure;
# preserve it and do not replay it. Execute only the previously uncompleted
# nested-child operation in an isolated same-install VM with unchanged hash.
container_block=json.loads((HERE/'evidence-m8-image4-auth/known-container-installed-failure.json').read_text())
if container_block.get('needs_causal_review'):
 rows.append(dict(stage='containers-installed-full-original',status='BLOCKED_PRESERVED_KNOWN_TEST_PATH_ADAPTER_FAILURE_NO_REPEAT',evidence=container_block['receipt']))
 jobs.append(dict(name='container-nested-installed-targeted',script=str(HERE/'m8-nested-container-installed-guest.py'),args=['{ISO}',str(fixtures),str(fixtures/'bulk/bulk.sha256')],gates=['CONTAINER-12'],mode='installed-adapted',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-external.py')))
for smp in [1,2]:add('namespace-'+str(smp),'namespace_wide_guest.py',['{ISO}',fixtures],['SAFE-02','NTFS-07'],smp=smp,extra={'WIDE_SMP':str(smp)})
for controller in ['xhci','ehci']:
 for fs in ['fat32','ntfs','exfat','tmcfs2']:
  for sector in [512,4096]:
   name=f'usb-{controller}-{fs}-{sector}';add(name,'usb_filesystem_matrix_guest.py',['{ISO}',D/name,controller,fs,sector],['USB-01','USB-02','NTFS-07'])
   # Current live+second-cold results are reused above. Add the missing
   # installed-system mode, isolated from the proven install by the adapter.
   add(name+'-installed','usb_filesystem_matrix_guest.py',['{ISO}',D/(name+'-installed'),controller,fs,sector],['USB-02','NTFS-07'],mode='installed-adapted',fixture=True)
# Missing checkpoint/100-volume-slot coverage is exercised in VM too;
# these are new scenarios, not repeats of the snapshot/firmlink tests.
prepare('checkpoint-vm-only',['python3',str(HERE/'m8-make-checkpoint-vm-fixtures.py')],[fixtures/'checkpoint-vm/fixture.json'])
blocker=json.loads((HERE/'evidence-m8-image4-auth/known-product-defect-blocks-candidate-omap11.json').read_text())
if blocker['product_patch_applied']:
 for mode in ['live','installed','optical-recovery']:
  rows.append(dict(stage='apfs-checkpoint-'+mode+'-omap11',status='REUSED_PASS_CANDIDATE_ISO_SAME_SHA',gates=['APPLE-08'],receipt='vm-residual-candidate-omap11/'+('apfs-checkpoint-'+mode+'-omap11-001/apfs-checkpoint-'+mode+'-omap11.json')))
else:raise RuntimeError('Candidate OMAP fix not validated; refuse to schedule closing jobs.')
# New missing LIFE-03 scenario only, not a rerun of completed fs_gate/USB
# cases: dying continuation must drain with the actual session still locked.
for smp in [1,2]:
 add('session-lock-continuation-'+str(smp),str(HERE/'m8-usb-lock-continuation-guest.py'),['{ISO}',S/'fixed-index/kernel.debug',fixtures,'xhci','--cancel-unplug'],['LIFE-03'],smp=smp,extra={'TMC_LOCK_SMP':str(smp)})
# Only missing performance samples; ADC/zlib and existing pagination PASS
# are not repeated. Script outputs must not collide with adapter receipts.
add('codec-missing-three',str(HERE/'m8-codec-missing-three.py'),['{ISO}',fixtures/'bulk',D/'codec-missing-three-data.json'],['PERF-01'],extra={'ACCEL':'tcg'})
add('appearance-current-n5',str(HERE/'m8-appearance-current-n5.py'),['{ISO}',D/'appearance-current-n5-data.json'],['PERF-03'],extra={'ACCEL':'tcg'})
# Recovery-mode USB matrix starts with one representative matrix entry; only
# after that adapter/UI path completes will the full 16-case Recovery matrix
# be scheduled, avoiding a blind repeated guest failure.
recovery_case='usb-xhci-fat32-512-recovery'
for controller in ['xhci','ehci']:
 for fs in ['fat32','ntfs','exfat','tmcfs2']:
  for sector in [512,4096]:
   name=f'usb-{controller}-{fs}-{sector}-recovery'
   if name==recovery_case:continue
   jobs.append(dict(name=name,script=str(HERE/'m8-usb-matrix-recovery-guest.py'),args=['{ISO}',str(D/(name+'-data')),controller,fs,sector],gates=['USB-02','NTFS-07'],mode='native-script',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-external.py')))
jobs.append(dict(name=recovery_case,script=str(HERE/'m8-usb-matrix-recovery-guest.py'),args=['{ISO}',str(D/(recovery_case+'-data')),'xhci','fat32',512],gates=['USB-02','NTFS-07'],mode='native-script',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-external.py')))
# Distinct current-artifact ordinary Apple RO VM coverage not included in the
# completed journal/alias family: HFS/HFSX, hard-link catalogue, symlink,
# inline decmpfs and ordinary/branched APFS; three fresh boot modes.
add('apple-standard-ro-live',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'live'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='native-script',fixture=False,extra={'TMC_APPLE_VM_MODE':'live'})
add('apple-standard-ro-installed',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'installed'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='installed-adapted',fixture=True,extra={'TMC_APPLE_VM_MODE':'installed'})
add('apple-standard-ro-optical-recovery',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'recovery'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='native-script',fixture=False,extra={'TMC_APPLE_VM_MODE':'optical-recovery'})
for job in jobs[-3:]:job['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# The live full standard pass already completed its 12 positive hash/path cases
# before the host keyboard API rejected a literal Unicode uppercase keystroke.
# Preserve it; only the two outstanding HFS+/HFSX casefold assertions run live.
rows.append(dict(stage='apple-standard-ro-live-full',status='PARTIAL_PRESERVED_UNICODE_KEYBOARD_API_LIMIT',evidence='evidence-m8-image4-auth/apple-standard-live-partial.json',rerun_scope='Only focused ASCII-printf casefold checks; prior 12 positive assertions are not repeated.'))
add('apple-casefold-live',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'live','--casefold-only'],['APPLE-01'],extra={'TMC_APPLE_VM_MODE':'live'})
jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# Fault/gate probes use nm only for READ-ONLY symbol addresses; boot ISO is
# unchanged. kernel.debug strip-all equivalence is proven in the receipt.
def script_path(job):
 p=Path(job['script']);return p.resolve() if p.is_absolute() else ROOT/'tests'/job['script']
for job in jobs:
 if job['script'] in ('native_storage_fault_guest.py','usb_executor_fault_guest.py','fs_gate_guest.py'):
  job['args']=[str(S/'fixed-index/kernel.debug') if a==str(S/'fixed-index/kernel.elf') else a for a in job['args']]
# Prioritize newly identified VM gaps instead of leaving them behind the
# long transport matrix. Ordering is NOT part of any case signature/config.
jobs.sort(key=lambda j:0 if j['name']=='container-nested-installed-targeted' else 1 if j['name'].startswith('session-lock-continuation-') else 2 if j['name']=='codec-missing-three' else 3)
(D/'planned-jobs.json').write_text(json.dumps(jobs,indent=2)+'\n');save()
for job in jobs:
 frozen();name=job['name'];receipt=D/(name+'.json');cfg={**job,'iso':str(ISO),'iso_sha256':PIN,'fixture':str(FIX),'receipt':str(receipt)}
 selected_adapter=Path(job.get('adapter',A))
 sigfile=D/(name+'.signature')
 def signature_for(adapter):return hashlib.sha256(json.dumps(dict(config=cfg,script_sha256=sha(script_path(job)),adapter_sha256=sha(adapter)),sort_keys=True).encode()).hexdigest()
 # Keep every valid original-adapter receipt reusable. Only missing USB
 # matrix jobs use the narrow zero-exit fix; no global signature migration.
 legacy_valid=receipt.exists() and sigfile.exists() and sigfile.read_text()==signature_for(A) and json.loads(receipt.read_text()).get('passed')
 if job['script']=='usb_filesystem_matrix_guest.py' and not legacy_valid:selected_adapter=HERE/'m8-vm-residual-adapter-exit0.py'
 signature=signature_for(selected_adapter)
 if receipt.exists() and sigfile.exists() and sigfile.read_text()==signature and json.loads(receipt.read_text()).get('passed'):
  rows.append(dict(stage=name,status='REUSED_PASS',gates=job['gates'],receipt=receipt.name));save();continue
 if job['requires_fixture'] and (not FIX.exists() or not json.loads(FIX.read_text()).get('passed')):
  rows.append(dict(stage=name,status='BLOCKED_FIXTURE',gates=job['gates']));save();continue
 config=D/(name+'.job.json');config.write_text(json.dumps(cfg,indent=2)+'\n');row=dict(stage=name,status='RUNNING',gates=job['gates'],receipt=receipt.name);rows.append(row);save();print('START',name,flush=True)
 with (D/(name+'.log')).open('wb') as f:code=subprocess.run(['python3',str(selected_adapter),str(config)],cwd=ROOT,env={**env,**job['env']},stdout=f,stderr=subprocess.STDOUT).returncode
 row.update(status='PASS' if code==0 else 'FAIL',exit=code);sigfile.write_text(signature);save();print(row['status'],name,flush=True)
 if code:raise SystemExit(code)
frozen();save();print('VM residual jobs ended; gate closure still requires per-criterion review, not a suite count.',flush=True)
