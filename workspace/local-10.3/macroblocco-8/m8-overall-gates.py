"""Sequential overall M8 software gates on one fresh experimental artifact.
No hardware/full-M8 claim. Each installed gate gets its own clone of the actual
GUI installation, including NVRAM; no format/account injection in installer proof.
"""
from pathlib import Path
import os,subprocess,json,time,hashlib,tempfile,shutil
ROOT=Path('/home/user/tinymacOS');OUT=Path('/var/tmp/tmc-overall');os.chdir(ROOT)
os.environ.update(TOOLROOT=str(OUT/'tools'),TMC_BUILD=str(OUT/'build'),TMC_FONT=str(ROOT/'assets/type.tfn'),TMC_QA_DIR=str(OUT/'qa'),TMC_STAGE_ISO=str(OUT/'build/tinymacOS-10.2.6-x86_64.iso'),TMC_TEST_ISO=str(OUT/'build/tinymacOS-10.2.6-x86_64.iso'),PYTHONPATH='/usr/local/lib/python3.13/site-packages:'+str(OUT/'python'),LD_LIBRARY_PATH=str(OUT/'tools/usr/lib/x86_64-linux-gnu'),ACCEL='tcg',TMC_SOURCE_COMMIT='271fd2717db40d74e128e6afe444812a58a872cd')
os.environ['PATH']='/usr/bin:/usr/sbin:'+str(OUT/'tools/usr/bin')+':'+str(OUT/'tools/usr/sbin')+':'+os.environ['PATH']
(OUT/'qa').mkdir(exist_ok=True);rows=[]
def digest(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def sources():return {str(p.relative_to(ROOT)):digest(p) for p in sorted(ROOT.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.json','.py','.sh') and '__pycache__' not in p.parts}
before=sources();(OUT/'source-before.json').write_text(json.dumps(before,indent=2)+'\n')
iso=Path(os.environ['TMC_STAGE_ISO']);art={n:digest(OUT/'build'/n) for n in ['tinymacOS-10.2.6-x86_64.iso','KernelCache','RecoveryKernel.elf','BOOTX64.EFI']};(OUT/'artifact.json').write_text(json.dumps(art,indent=2)+'\n')
def run(name,args,timeout=1500,qa=None):
 print('START',name,flush=True);t=time.monotonic();log=OUT/(name+'.log');env=os.environ.copy();env['TMC_QA_DIR']=str(qa or OUT/'qa')
 with log.open('wb') as f:
  try:code=subprocess.run(args,stdout=f,stderr=subprocess.STDOUT,env=env,timeout=timeout).returncode
  except subprocess.TimeoutExpired:code=124
 row=dict(test=name,args=args,exit=code,seconds=round(time.monotonic()-t,3),log=log.name,sha256=digest(log),qa=str(qa or OUT/'qa'));rows.append(row);(OUT/'current.json').write_text(json.dumps(dict(scope='Fresh overall/performance software gate attempts; not complete61gate/physical acceptance',iso_sha256=art[iso.name],rows=rows),indent=2)+'\n');print(row,flush=True);return code
if run('install-512',['python3','tests/fs2_install_guest.py'],1800):raise SystemExit(1)
fixture=json.loads((OUT/'qa/fs2-install-guest-result.json').read_text());assert fixture['passed'];base=Path(fixture['work']);clones=[]
def installed(name):
 w=Path(tempfile.mkdtemp(prefix='tmc-fs2-install-'+name+'-',dir='/var/tmp'));(w/'target').mkdir();(w/'evidence').mkdir();qa=OUT/('qa-'+name);qa.mkdir(exist_ok=True)
 for leaf in ['system.raw','vars.fd']:subprocess.run(['cp','--reflink=auto','--sparse=always',str(base/'target'/leaf),str(w/'target'/leaf)],check=True)
 j={**fixture,'work':str(w),'cloned_from_real_gui_install':str(base),'clone_scope':'Independent disposable test clone, not another installation proof'};(qa/'fs2-install-guest-result.json').write_text(json.dumps(j,indent=2)+'\n');clones.append(dict(test=name,work=str(w),source=str(base)));(OUT/'clones.json').write_text(json.dumps(clones,indent=2)+'\n');return qa
for name,script in [('backup-ui','fs2_backup_ui_guest.py'),('finder-transfers','finder_transfers_guest.py'),('catalogue','diskutility_catalogue_guest.py'),('filepanel','filepanel_roundtrip_guest.py'),('export','volume_export_guest.py')]:
 qa=(OUT/'qa-backup-ui') if name=='filepanel' else installed(name)
 args=['python3','tests/'+script]+([str(qa/'fs2-install-guest-result.json')] if name=='filepanel' else [])
 run(name,args,2400,qa)
qa=installed('pagination');run('pagination',['python3','tests/pagination_tcg_guest.py',str(qa/'fs2-install-guest-result.json'),str(iso),str(OUT/'pagination-result.json'),'--seed'],1800,qa)
run('install-4kn',['python3','tests/native4k_install_guest.py'],1800)
run('recovery-no-install',['python3','tests/recovery_no_install_guest.py'],600)
for name,script in [('appearance','appearance8_guest.py'),('priority','priority8_guest.py'),('mc-optics','mc8_optics_guest.py'),('mount','mount8_guest.py')]:run(name,['python3','tests/'+script,str(iso)],900)
# Five independent same-configuration appearance captures, serialized and idle.
for sample in range(1,6):run('appearance-perf-'+str(sample),['python3','tests/appearance8_benchmark.py',str(iso),str(OUT/('appearance-perf-'+str(sample)+'.json'))],900)
run('animation',['python3','tests/animation_performance_guest.py'],900)
after=sources();(OUT/'source-after.json').write_text(json.dumps(after,indent=2)+'\n');changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(OUT/'source-changes.json').write_text(json.dumps(changed,indent=2)+'\n');assert all(digest(OUT/'build'/n)==h for n,h in art.items());print('SOURCE_CHANGES',changed,flush=True)
raise SystemExit(int(bool(changed) or any(r['exit'] for r in rows)))
