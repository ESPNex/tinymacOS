"""Fresh serialized VM stage for the 60 software gates plus USB-04 VM simulation.
One guest at a time. No pre-reset PASS is inherited; stop on first failure so
product/test corrections and a new ISO can be made before resuming.
"""
from pathlib import Path
import os,sys,select,json,hashlib,subprocess,time,gzip,urllib.request,shutil
ROOT=Path('/home/user/tinymacOS');HERE=Path(__file__).resolve().parent;S=Path(os.environ.get('TMC_FRESH_ROOT','/var/tmp/tmc-matrix-fresh-20261118'));D=S/'vm-residual';D.mkdir(exist_ok=True);P=Path(os.environ.get('TMC_FRESH_EVIDENCE',HERE/'fresh-vm-60-20261118/vm-evidence'));P.mkdir(parents=True,exist_ok=True)
FROZEN=S/'frozen-sources-index.json'
if not FROZEN.exists():
 with gzip.open(HERE/'evidence-m8-image4-auth/frozen-sources-index.json.gz','rb') as f:FROZEN.write_bytes(f.read())
ISO=Path(os.environ.get('TMC_FRESH_ISO',S/'fixed-index/tinymacOS-10.2.6-x86_64.iso'));PIN=os.environ.get('TMC_FRESH_ISO_SHA256','441eaafe80239692d92d5a8e56d3ebe5f59b6f532037f736572bd980f87937a1');FIX=S/'evidence/installed/fs2-install-guest-result.json';A=HERE/'m8-vm-residual-adapter-external.py';rows=[]
def sha(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def save():
 (P/'status.json').write_text(json.dumps(dict(all_61_closed=False,scope=__doc__,iso_sha256=PIN,jobs=rows),indent=2)+'\n')
 for p in D.glob('*'):
  if p.is_file() and p.suffix in ('.log','.json'):(P/(p.name+('.gz' if p.suffix=='.log' else ''))).write_bytes(gzip.compress(p.read_bytes(),mtime=0) if p.suffix=='.log' else p.read_bytes())
env={**os.environ,'PATH':'/sbin:/usr/sbin:'+os.environ['PATH'],'PYTHONPATH':str(ROOT/'tests')+':'+str(S/'python'),'TMC_BUILD':str(S/'fixed-index'),'TMC_STAGE_ISO':str(ISO),'TMC_FONT':str(ROOT/'assets/type.tfn'),'OVMF_DIR':'/usr/share/OVMF','TOOLROOT':'/','TMC_QA_DIR':str(S/'evidence/installed')}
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
# Build independent guest-only media under this fresh matrix root; no old
# fixture tree or PASS receipt is imported. The tiny ISO contains the exact
# proof string consumed by the black-box retail scripts.
iso_source=fixtures/'iso-source';iso_source.mkdir(parents=True,exist_ok=True)
(iso_source/'proof.txt').write_text('IMAGE8_ISO_CONTENT\n')
if not (fixtures/'test.iso').exists():subprocess.run(['xorriso','-as','mkisofs','-quiet','-o',str(fixtures/'test.iso'),str(iso_source)],check=True)
assert (fixtures/'test.iso').stat().st_size%512==0
prepare('image8-manager-fixtures',['python3','tests/make-image8-manager-fixtures.py',str(fixtures)],[fixtures/'normal.dmg',fixtures/'corrupt.dmg'])
prepare('image-container-fixtures',['python3','tests/make-image-container-fixtures.py',str(fixtures)],[fixtures/'set-first.dmg',fixtures/'ndif-raw-macbinary1.bin'])
prepare('image-stream-volume',['python3','tests/make-image-stream-volume.py',str(fixtures/'bulk')],[fixtures/'bulk/bulk.sha256',fixtures/'bulk/adc.dmg',fixtures/'bulk/zlib.dmg',fixtures/'bulk/bzip.dmg',fixtures/'bulk/xz.dmg',fixtures/'bulk/lzfse.dmg'])
prepare('apfs-advanced',['python3','tests/make-apfs-advanced-fixtures.py',str(fixtures)],[fixtures/'apfs-firmlink-stream.img'])
prepare('hfs-journal',['python3','tests/make-hfs-journal-fixtures.py',str(fixtures/'journal-fixtures')],[fixtures/'journal-fixtures/journal-le-512-wrap.img'])
prepare('hfs-alias',['python3','tests/make-hfs-alias-fixtures.py',str(fixtures/'alias-fixtures')],[fixtures/'alias-fixtures/aliases.img'])
prepare('fusion',['python3','tests/make-apfs-fusion-seal-fixtures.py',str(fixtures/'fusion')],[fixtures/'fusion/fusion-dirty.img'])
prepare('long-stream',['python3','tests/make-fs-gate-fixture.py',str(fixtures/'long')],[fixtures/'long/fixture.json',fixtures/'long/long.dmg'])
# The installed-target clone is fixture preparation, not INSTALL-01 acceptance.
# INSTALL-01 is rerun in its matrix slot with the same current ISO.
corpus=S/'apple-original';corpus.mkdir(exist_ok=True)
for name,pin in [('SF-Mono','6d4a0b78e3aacd06f913f642cead1c7db4af34ed48856d7171a2e0b55d9a7945'),('NY','1c2eedb4526cc0f326f8b7ea978f5a433756476a2c8c56072537608edb88f8f4')]:
 p=corpus/(name+'.dmg')
 if not p.exists():
  url='https://devimages-cdn.apple.com/design/resources/download/'+name+'.dmg';data=urllib.request.urlopen(url,timeout=90).read(8<<20);assert hashlib.sha256(data).hexdigest()==pin;p.write_bytes(data)
 assert sha(p)==pin
jobs=[]
def add(name,script,args,gates,mode='native-script',smp=2,fixture=False,extra=None):
 jobs.append(dict(name=name,script=script,args=list(map(str,args)),gates=gates,mode=mode,smp=smp,requires_fixture=fixture,env=extra or {}))
# First current-artifact guest gate in this clean run: M0/integrity UI smoke.
add('safe-01-m0-ui',str(HERE/'fresh-vm-60-20261118/m0_ui_guest_fresh.py'),[],['SAFE-01'])
jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# Same freshly built ISO: genuine Image4 live, installed and optical Recovery.
image4_corpus=S/'image4-corpus'
image4_source=Path(os.environ.get('TMC_IMAGE4_CORPUS',S/'image4-download'))
if not (image4_source/'096-63034-082.dmg').exists():subprocess.run(['python3',str(ROOT/'tests/fetch-image4-corpus.py'),str(image4_source)],check=True,env=env)
if not image4_corpus.exists():shutil.copytree(image4_source,image4_corpus)
for source,pin in [('096-63034-082.dmg','d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe'),('ticket.im4m','5d664050cd6b5d4e2452f5ca73f8dee44e299e5386ce839b7f5d5973bc75d778'),('096-63034-082.dmg.root_hash','80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343')]:assert sha(image4_corpus/source)==pin
for mode,extra,fixture in [('live',[],False),('installed',['--installed',FIX],True),('optical-recovery',['--optical-recovery'],False)]:
 add('image4-'+mode,'image4_guest.py',['{ISO}',image4_corpus,D/('image4-'+mode+'.json')]+extra,['APPLE-09'],mode='native-script',fixture=fixture)
 jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# No old run receipts or PASS indices are loaded in this fresh S directory.
# Priority: reuse GUI install, test actual 4Kn install separately, then GUI/backup.
add('native4k-install','native4k_install_guest.py',[],['INSTALL-01'],extra={'TMC_QA_DIR':str(D/'native4k')})
add('backup-ui','fs2_backup_ui_guest.py',[],['UI-05','INSTALL-02','PERF-02'],fixture=True)
add('chooser-roundtrip','filepanel_roundtrip_guest.py',[FIX],['UI-05'],fixture=True)
# Catalogue's isolated snapshot fixture is prepared after the fresh installer setup below.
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
# Do not schedule the known full installed batch: its nested child path is
# shifted by one additional disk in the private-clone adapter. Preserve that
# original FAIL; run only the previously uncompleted targeted child probe.
# Execute it in an isolated same-install VM with the same pinned ISO.
container_block=json.loads((HERE/'evidence-m8-image4-auth/known-container-installed-failure.json').read_text())
if container_block.get('needs_causal_review'):
 rows.append(dict(stage='containers-installed-full-original',status='BLOCKED_PRESERVED_KNOWN_TEST_PATH_ADAPTER_FAILURE_NO_REPEAT',evidence=container_block['receipt']))
 jobs.append(dict(name='container-nested-installed-targeted',script=str(HERE/'m8-nested-container-installed-guest.py'),args=['{ISO}',str(fixtures),str(fixtures/'bulk/bulk.sha256')],gates=['CONTAINER-12'],mode='installed-adapted',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-external.py')))
for smp in [1,2]:add('namespace-'+str(smp),'namespace_wide_guest.py',['{ISO}',fixtures],['SAFE-02','NTFS-07'],smp=smp,extra={'WIDE_SMP':str(smp)})
for controller in ['xhci','ehci']:
 for fs in ['fat32','ntfs','exfat','tmcfs2']:
  for sector in [512,4096]:
   name=f'usb-{controller}-{fs}-{sector}';add(name,'usb_filesystem_matrix_guest.py',['{ISO}',D/name,controller,fs,sector],['USB-01','USB-02','NTFS-07'])
   jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-systemexit.py')
   # Current live+second-cold results are reused above. Add the missing
   # installed-system mode, isolated from the proven install by the adapter.
   add(name+'-installed','usb_filesystem_matrix_guest.py',['{ISO}',D/(name+'-installed'),controller,fs,sector],['USB-02','NTFS-07'],mode='installed-adapted',fixture=True)
   jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-systemexit.py')
# Missing checkpoint/100-volume-slot coverage is exercised in VM too;
# these are new scenarios, not repeats of the snapshot/firmlink tests.
prepare('checkpoint-vm-only',['python3',str(HERE/'m8-make-checkpoint-vm-fixtures.py'),str(fixtures/'checkpoint-vm')],[fixtures/'checkpoint-vm/fixture.json',fixtures/'checkpoint-vm/apfs-checkpoint-tree.img'])
for mode in ['live','installed-adapted','optical-recovery']:
 add('apfs-checkpoint-'+mode,str(HERE/'m8-apfs-checkpoint-guest.py'),['{ISO}',fixtures/'checkpoint-vm']+(['--recovery'] if mode=='optical-recovery' else []),['APPLE-08'],mode='native-script' if mode in ('live','optical-recovery') else mode,fixture=mode=='installed-adapted')
 jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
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
add('USB-04-vm-simulation-only','usb_filesystem_matrix_guest.py',['{ISO}',D/'usb04-vm-sim','xhci','fat32',512],['USB-04'],mode='native-script',fixture=False)
jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-systemexit.py')
recovery_case='usb-xhci-fat32-512-recovery'
for controller in ['xhci','ehci']:
 for fs in ['fat32','ntfs','exfat','tmcfs2']:
  for sector in [512,4096]:
   name=f'usb-{controller}-{fs}-{sector}-recovery'
   if name==recovery_case:continue
   jobs.append(dict(name=name,script=str(HERE/'m8-usb-matrix-recovery-guest.py'),args=['{ISO}',str(D/(name+'-data')),controller,fs,sector],gates=['USB-02','NTFS-07'],mode='native-script',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-systemexit.py')))
jobs.append(dict(name=recovery_case,script=str(HERE/'m8-usb-matrix-recovery-guest.py'),args=['{ISO}',str(D/(recovery_case+'-data')),'xhci','fat32',512],gates=['USB-02','NTFS-07'],mode='native-script',smp=2,requires_fixture=True,env={},adapter=str(HERE/'m8-vm-residual-adapter-systemexit.py')))
# Distinct current-artifact ordinary Apple RO VM coverage not included in the
# completed journal/alias family: HFS/HFSX, hard-link catalogue, symlink,
# inline decmpfs and ordinary/branched APFS; three fresh boot modes.
add('apple-standard-ro-live',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'live'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='native-script',fixture=False,extra={'TMC_APPLE_VM_MODE':'live'})
add('apple-standard-ro-installed',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'installed'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='installed-adapted',fixture=True,extra={'TMC_APPLE_VM_MODE':'installed'})
add('apple-standard-ro-optical-recovery',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'recovery'],['APPLE-01','APPLE-02','APPLE-04','APPLE-05'],mode='native-script',fixture=False,extra={'TMC_APPLE_VM_MODE':'optical-recovery'})
for job in jobs[-3:]:job['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# Fresh run: no old partial assertions are inherited.
add('apple-casefold-live',str(HERE/'m8-apple-standard-ro-guest.py'),['{ISO}',fixtures,'live','--casefold-only'],['APPLE-01'],extra={'TMC_APPLE_VM_MODE':'live'})
jobs[-1]['adapter']=str(HERE/'m8-vm-residual-adapter-external.py')
# Fault/gate probes use nm only for READ-ONLY symbol addresses; boot ISO is
# unchanged. kernel.debug strip-all equivalence is proven in the receipt.
def script_path(job):
 p=Path(job['script']);return p.resolve() if p.is_absolute() else ROOT/'tests'/job['script']
for job in jobs:
 if job['script'] in ('native_storage_fault_guest.py','usb_executor_fault_guest.py','fs_gate_guest.py'):
  job['args']=[str(S/'fixed-index/kernel.debug') if a==str(S/'fixed-index/kernel.elf') else a for a in job['args']]
# Canonical gate order from the reset matrix; within a gate run jobs by name.
order=[c['id'] for c in json.loads((HERE/'fresh-vm-60-20261118/matrix.json').read_text())['cases']]
rank={gate:i for i,gate in enumerate(order)}
jobs.sort(key=lambda j:(min((rank.get(g,999) for g in j['gates']),default=999),j['name']))
(D/'planned-jobs.json').write_text(json.dumps(jobs,indent=2)+'\n');save()
fixture_ok=False
if FIX.exists():
 try:
  fx=json.loads(FIX.read_text());fixture_ok=bool(fx.get('passed') and fx.get('iso_sha256')==PIN)
 except (OSError,ValueError):fixture_ok=False
if not fixture_ok:
 if FIX.exists():FIX.unlink()
 print('PREPARE fresh installed-target fixture (not an acceptance row)',flush=True)
 setup_env={**env,'TMC_QA_DIR':str(FIX.parent),'TMC_STAGE_ISO':str(ISO),'TMC_BUILD':str(S/'fixed-index'),'TMC_FONT':str(ROOT/'assets/type.tfn'),'TOOLROOT':'/','PATH':'/sbin:/usr/sbin:'+os.environ['PATH']}
 setup_cfg={'name':'fresh-install-fixture-setup','script':'fs2_install_guest.py','args':[],'gates':['INSTALL-01'],'mode':'native-script','smp':2,'requires_fixture':False,'env':{},'iso':str(ISO),'iso_sha256':PIN,'fixture':str(FIX),'receipt':str(D/'prepare-fresh-install-adapter.json'),'adapter':str(HERE/'m8-vm-residual-adapter-external.py')}
 setup_path=D/'prepare-fresh-install.job.json';setup_path.write_text(json.dumps(setup_cfg,indent=2)+'\n')
 with (D/'prepare-fresh-install-fixture.log').open('wb') as f:
  code=subprocess.run(['python3',str(HERE/'m8-vm-residual-adapter-external.py'),str(setup_path)],cwd=ROOT,env=setup_env,stdout=f,stderr=subprocess.STDOUT).returncode
 if code or not FIX.exists() or not json.loads(FIX.read_text()).get('passed') or json.loads(FIX.read_text()).get('iso_sha256')!=PIN:
  rows.append(dict(stage='prepare-fresh-installed-fixture',status='FAIL',exit=code));save();raise SystemExit(1)
 rows.append(dict(stage='prepare-fresh-installed-fixture',status='READY_NOT_ACCEPTANCE',exit=0));save()
prepare('catalogue-isolation',['python3',str(HERE/'m8-prepare-catalogue-clone-fresh-matrix.py')],[D/'catalogue-clone.json'])
assert json.loads((D/'catalogue-clone.json').read_text())['passed']
for job in jobs:
 frozen();name=job['name'];receipt=D/(name+'.json');cfg={**job,'iso':str(ISO),'iso_sha256':PIN,'fixture':str(FIX),'receipt':str(receipt)}
 selected_adapter=Path(job.get('adapter',A))
 sigfile=D/(name+'.signature')
 def signature_for(adapter):return hashlib.sha256(json.dumps(dict(config=cfg,script_sha256=sha(script_path(job)),adapter_sha256=sha(adapter)),sort_keys=True).encode()).hexdigest()
 # Fresh directory means reuse is allowed only for PASS results from this
 # same matrix run, same ISO and exact assertion/adapter signatures.
 signature=signature_for(selected_adapter)
 if receipt.exists() and sigfile.exists() and sigfile.read_text()==signature and json.loads(receipt.read_text()).get('passed'):
  rows.append(dict(stage=name,status='REUSED_PASS',gates=job['gates'],receipt=receipt.name));save();continue
 if job['requires_fixture'] and (not FIX.exists() or not json.loads(FIX.read_text()).get('passed')):
  raise RuntimeError('Required fresh installed fixture missing or failed before '+name)
 config=D/(name+'.job.json');config.write_text(json.dumps(cfg,indent=2)+'\n');row=dict(stage=name,status='RUNNING',gates=job['gates'],receipt=receipt.name);rows.append(row);save();print('START',name,flush=True)
 with (D/(name+'.log')).open('wb') as f:code=subprocess.run(['python3',str(selected_adapter),str(config)],cwd=ROOT,env={**env,**job['env']},stdout=f,stderr=subprocess.STDOUT).returncode
 row.update(status='PASS' if code==0 else 'FAIL',exit=code);sigfile.write_text(signature);save();print(row['status'],name,flush=True)
 if code:raise SystemExit(code)
frozen();save();print('VM residual jobs ended; gate closure still requires per-criterion review, not a suite count.',flush=True)
