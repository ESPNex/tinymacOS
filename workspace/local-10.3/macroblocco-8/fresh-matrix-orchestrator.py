#!/usr/bin/env python3
"""One serialized host-then-guest acceptance run; no hardware-certification claim."""
from pathlib import Path
import os,sys,json,hashlib,subprocess,time,gzip,shutil
HERE=Path(__file__).resolve().parent
ROOT=Path('/home/user/tinymacOS')
MATRIX=HERE/'fresh-vm-60-20261118/matrix.json'
ISO=Path(os.environ.get('TMC_FRESH_ISO','/var/tmp/tmc-build-fresh-rerun1/tinymacOS-10.2.6-x86_64.iso')).resolve()
assert ISO.is_file(),f'missing freshly built ISO: {ISO}'
def sha(p):
    with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
PIN=sha(ISO)
BUILD=ISO.parent
ARTIFACTS={n:sha(BUILD/n) for n in ['kernel.debug','kernel.elf','RecoveryKernel.elf','BOOTX64.EFI'] if (BUILD/n).is_file()}
S=Path('/var/tmp/tmc-matrix-'+PIN[:12])
D=S/'vm-residual'
P=HERE/'fresh-vm-60-20261118/vm-evidence'
P.mkdir(parents=True,exist_ok=True)
print('MATRIX',MATRIX,flush=True)
print('ARTIFACT',ISO,'SHA256',PIN,flush=True)
print('RESOURCE POLICY: serial host suites; then one QEMU guest at a time; no parallel test/build jobs.',flush=True)

# Refresh source freeze index from the accepted candidate path list, but require
# all paths to exist. A product fix must be rebuilt and its new ISO hash recorded.
manifest_gz=HERE/'product-corrections/omap-subtype-11/frozen-sources-index-candidate.json.gz'
if not manifest_gz.exists():raise SystemExit('candidate source index missing; refuse acceptance')
manifest=json.loads(gzip.decompress(manifest_gz.read_bytes()))
missing=[n for n in manifest if not (ROOT/n).is_file()]
if missing:raise SystemExit('source-index paths missing: '+repr(missing[:10]))
manifest={n:sha(ROOT/n) for n in manifest}
S.mkdir(parents=True,exist_ok=True)
for sub in ['evidence','python','vm-residual']:(S/sub).mkdir(exist_ok=True)
fixed=S/'fixed-index'
if fixed.exists() or fixed.is_symlink():
    if fixed.is_symlink():fixed.unlink()
    else:shutil.rmtree(fixed)
fixed.symlink_to(BUILD,target_is_directory=True)
(S/'frozen-sources-index.json').write_text(json.dumps(manifest,indent=2)+'\n')

# If the artifact changed, old PASS receipts are not inherited. Preserve FAILs.
old_status=P/'status.json'
if old_status.exists():
    try:old_sha=json.loads(old_status.read_text()).get('iso_sha256')
    except Exception:old_sha=None
    if old_sha and old_sha!=PIN:
        for p in list(P.rglob('*.json')):
            try:d=json.loads(p.read_text())
            except Exception:continue
            if isinstance(d,dict) and d.get('passed') is True:
                for lp in [p.with_suffix('.log.gz'),p.with_suffix('.log')]:
                    if lp.exists():lp.unlink()
                p.unlink()
        if old_status.exists():old_status.unlink()

matrix=json.loads(MATRIX.read_text())
matrix['iso_sha256']=PIN
matrix['build_artifact']={'path':str(ISO),'sha256':PIN,'rebuilt_from_current_source':True}
matrix['status']='HOST_STAGE_RUNNING'
matrix['execution_policy']='Host suites first (serial, ASan/UBSan enabled where suite provides them), then all guest jobs serially. On first failure halt, correct, rebuild ISO, and rerun affected matrix stage.'
for c in matrix['cases']:
    if c['id']=='USB-04':
        c['status']='PENDING_VM_SIMULATION_PHYSICAL_HARDWARE_NOT_CLAIMED'
        c['remaining']='Run emulated USB controller/media in VM as requested; this cannot close the physical controller/media certification.'
MATRIX.write_text(json.dumps(matrix,indent=2)+'\n')

suites=['10.3-foundation','appearance8','mc8-optics','drag8','finder-menus','finder-transfers','diskutility-catalogue','rename-dialog','browser-pages','boot-default','boot-display','firmware-boot','installer-flow','gop-modes','home-identity','disk-identifier','diskedit','partitions','large-disks','foreignfs','foreignfs-cache','fat-volume','ntfs-volume','ntfs-advanced','ntfs-streams-independent','namespace-wide','fs-gate','native-storage-faults','nvme','native4k-install','fs2-runtime','fs2-install','fs2-seed','fs2-convert','fs2-import','fs2-import-adapter','image-source-lifetime','image-stream','image-stream-performance','image8-checksums','image4','apple-ro-features','apple-volumes','apfs-advanced','apfs-owner-index','apfs-fusion-seal','hfs-journal','hfs-alias','lzbitmap','image8-manager','image8-raw-cache','usb-executor','usb8-storage','usb8-bulk','linux-usbcore','linux-usbcore-enumeration','linux-usbhid','linux-xhci','input-maintenance','legacy-offline','legacy-retirement']
assert len(suites)==61,len(suites)
# Attempt number is monotonic; each attempt gets a separate immutable log tree.
host_root=HERE/'fresh-vm-60-20261118/host-attempts';host_root.mkdir(exist_ok=True)
num=1
while (host_root/f'host-{num:02d}').exists():num+=1
OUT=host_root/f'host-{num:02d}';OUT.mkdir()
source_files=lambda:{str(p.relative_to(ROOT)):sha(p) for p in sorted(ROOT.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.py','.sh','.json') and '__pycache__' not in p.parts}
before=source_files();(OUT/'sources-before.json').write_text(json.dumps(before,indent=2)+'\n')
fixtures=Path('/var/tmp/tmc-close-omap11/fixtures')
if not (fixtures/'bulk/lzfse.dmg').is_file():raise SystemExit('host fixtures missing; create them outside the source tree first')
env={**os.environ,'PATH':'/sbin:/usr/sbin:'+os.environ.get('PATH',''),'TOOLROOT':'/','TMC_BUILD':str(BUILD),'TMC_STAGE_ISO':str(ISO),'TMC_TEST_ISO':str(ISO),'TMC_IMAGE8_ISO':str(ISO),'TMC_FONT':str(ROOT/'assets/type.tfn'),'TMC_QA_DIR':str(OUT/'qa'),'OVMF_DIR':'/usr/share/OVMF','TMC_M8_FIXTURES':str(fixtures),'TMC_IMAGE4_CORPUS':'/var/tmp/tmc-close/corpus','ASAN_OPTIONS':'detect_leaks=1:abort_on_error=1','UBSAN_OPTIONS':'halt_on_error=1:print_stacktrace=1','TMC_SOURCE_COMMIT':'271fd2717db40d74e128e6afe444812a58a872cd'}
(OUT/'run.json').write_text(json.dumps({'stage':'HOST','status':'RUNNING','iso':str(ISO),'iso_sha256':PIN,'suite_count':len(suites),'serial':True,'asan_options':env['ASAN_OPTIONS'],'ubsan_options':env['UBSAN_OPTIONS']},indent=2)+'\n')
print('HOST_STAGE_START',len(suites),'serial suites; ASan/UBSan runtime options set, sanitizer-enabled suite builds preserved.',flush=True)
results=[]
commands=[('m0-static',['python3','tests/test-m0.py'])]
for s in suites:
    args=['bash',f'tests/test-{s}.sh']
    if s=='image-source-lifetime':args.append(str(fixtures))
    if s=='lzbitmap' and os.environ.get('TMC_LZBITMAP_CORPUS'):args.append(os.environ['TMC_LZBITMAP_CORPUS'])
    commands.append((s,args))
for name,args in commands:
    started=time.monotonic();log=OUT/(name+'.log')
    with log.open('wb') as f:
        try:code=subprocess.run(args,cwd=ROOT,env=env,stdout=f,stderr=subprocess.STDOUT,timeout=900).returncode
        except subprocess.TimeoutExpired:code=124
    row={'suite':name,'exit':code,'seconds':round(time.monotonic()-started,3),'log':log.name,'sha256':sha(log)}
    results.append(row)
    state={'stage':'HOST','status':'PASS' if code==0 else 'FAIL','iso_sha256':PIN,'completed':len(results),'total':len(commands),'results':results}
    (OUT/'results.json').write_text(json.dumps(state,indent=2)+'\n')
    print(('PASS' if code==0 else 'FAIL')+' HOST '+name+' exit='+str(code),flush=True)
    if code:
        state['stop_reason']='first host failure; no guest stage started'
        (OUT/'run.json').write_text(json.dumps(state,indent=2)+'\n')
        matrix=json.loads(MATRIX.read_text());matrix['status']='HOST_FAILED_REBUILD_REQUIRED';MATRIX.write_text(json.dumps(matrix,indent=2)+'\n')
        raise SystemExit(1)
after=source_files();changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k))
artifacts_after={n:sha(BUILD/n) for n in ARTIFACTS if (BUILD/n).is_file()}
(OUT/'sources-after.json').write_text(json.dumps(after,indent=2)+'\n');(OUT/'source-changes.json').write_text(json.dumps(changed,indent=2)+'\n')
(OUT/'build-artifacts-before.json').write_text(json.dumps(ARTIFACTS,indent=2)+'\n');(OUT/'build-artifacts-after.json').write_text(json.dumps(artifacts_after,indent=2)+'\n')
artifact_changes=sorted(n for n in ARTIFACTS if artifacts_after.get(n)!=ARTIFACTS[n])
if changed or artifact_changes or sha(ISO)!=PIN:
    (OUT/'run.json').write_text(json.dumps({'stage':'HOST','status':'FAIL_SOURCE_OR_ARTIFACT_MUTATION','iso_sha256':PIN,'source_changed':changed,'artifact_changed':artifact_changes,'iso_changed':sha(ISO)!=PIN},indent=2)+'\n')
    raise SystemExit('source/build artifact changed during host phase')
(OUT/'run.json').write_text(json.dumps({'stage':'HOST','status':'PASS','iso':str(ISO),'iso_sha256':PIN,'suites':results,'source_changes':[]},indent=2)+'\n')
print('HOST_STAGE_PASS',len(results),'tests; launching guest stage now.',flush=True)
matrix=json.loads(MATRIX.read_text());matrix['status']='HOST_PASS_GUEST_STAGE_RUNNING';MATRIX.write_text(json.dumps(matrix,indent=2)+'\n')

child=HERE/'m8-vm-residual-runner-fresh-matrix.py'
guest_env={**env,'TMC_FRESH_ISO':str(ISO),'TMC_FRESH_ISO_SHA256':PIN,'TMC_FRESH_ROOT':str(S),'TMC_STAGE_ISO':str(ISO),'TMC_BUILD':str(fixed),'TMC_QA_DIR':str(S/'evidence/installed'),'PYTHONPATH':str(ROOT/'tests')+':'+str(S/'python')}
vm_started=time.monotonic();code=subprocess.run(['python3','-u',str(child)],cwd=ROOT,env=guest_env).returncode
status_path=P/'status.json'
if status_path.exists():
    try:guest_status=json.loads(status_path.read_text())
    except Exception:guest_status={}
else:guest_status={}
state={'stage':'GUEST','exit':code,'seconds':round(time.monotonic()-vm_started,3),'iso_sha256':PIN,'status':guest_status.get('jobs',[])}
(OUT/'guest-run.json').write_text(json.dumps(state,indent=2)+'\n')
matrix=json.loads(MATRIX.read_text())
matrix['status']='GUEST_STAGE_FAILED_REBUILD_AND_RESUME' if code else 'GUEST_STAGE_COMPLETE_GATE_REVIEW_REQUIRED'
MATRIX.write_text(json.dumps(matrix,indent=2)+'\n')
print('GUEST_STAGE_EXIT',code,'matrix still requires per-gate criterion review; USB-04 remains VM-simulation-only.',flush=True)
raise SystemExit(code)
