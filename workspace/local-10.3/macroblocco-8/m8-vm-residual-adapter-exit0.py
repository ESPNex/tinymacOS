"""External VM test adapter, never production/input code.
Keeps all shipping assertions. Makes normalized non-executable launcher modes
explicit through bash. Optional installed/native-Recovery adaptation clones an
ALREADY GUI-installed same-ISO target, boots without ISO, and shifts only
literal disk identifiers for the extra system disk. Each transform is receipted.
"""
from pathlib import Path
import ast,hashlib,json,os,re,runpy,subprocess,sys,tempfile,time,traceback
ROOT=Path('/home/user/tinymacOS');sys.path.insert(0,str(ROOT/'tests'))
job=json.loads(Path(sys.argv[1]).read_text());out=Path(job['receipt']);out.parent.mkdir(parents=True,exist_ok=True)
script=ROOT/'tests'/job['script'];iso=Path(job['iso']);sha=lambda p:hashlib.file_digest(Path(p).open('rb'),'sha256').hexdigest()
assert sha(iso)==job['iso_sha256'];mode=job.get('mode','native-script');installed=mode in ('installed-adapted','recovery-adapted');created=[];boots=[];changes=[]
r=dict(passed=False,job=job,script_sha256=sha(script),adapter_sha256=sha(__file__),assertions_preserved=True,physical_hardware=False,boots=boots,results=[],literal_transforms=changes)
def save():out.write_text(json.dumps(r,indent=2)+'\n')
old_mkdtemp=tempfile.mkdtemp
def record_temp(*a,**k):
 p=old_mkdtemp(*a,**k);created.append(Path(p));return p
tempfile.mkdtemp=record_temp
from guest import Guest
from retail_guest import Retail
original_init=Guest.__init__;original_enroll=Retail.enroll
launcher=out.parent/'explicit-bash.sh';launcher.write_text('#!/bin/bash\nexec bash /home/user/tinymacOS/tools/run-qemu.sh "$@"\n');launcher.chmod(0o755)
clone=None
if installed:
 fixture=json.loads(Path(job['fixture']).read_text());assert fixture['passed'] and fixture['iso_sha256']==job['iso_sha256']
 origin=Path(fixture['work'])/'target';clone=Path(old_mkdtemp(prefix='tmc-residual-installed-',dir='/var/tmp'))
 subprocess.run(['cp','-a','--reflink=auto','--sparse=always',str(origin),str(clone/'target')],check=True)
 r['installed_origin']=str(origin);r['private_target_clone']=str(clone/'target');r['target_host_formatted']=False
 if mode=='installed-adapted':
  def unlock_instead(self,*a,**k):return self.unlock()
  Retail.enroll=unlock_instead

def init(self,boot_iso,work,evidence,tag,disk='persistent',live=False,capture_boot=False,boot_disk=False,launcher=None):
 if job.get('smp'):os.environ['TMC_SMP']=str(job['smp'])
 if installed:
  link=Path(work)/disk
  if link.exists():assert link.is_symlink() and link.resolve()==clone/'target'
  else:link.symlink_to(clone/'target',target_is_directory=True)
  boot_iso='/not-attached';live=False;boot_disk=True
  if mode=='installed-adapted':self.initial='Fs2Install'
 if launcher is None:launcher=out.parent/'explicit-bash.sh'
 boots.append(dict(work=str(work),disk=disk,live=live,boot_disk=boot_disk,iso=str(boot_iso),smp=os.environ.get('TMC_SMP'),storage=os.environ.get('TMC_STORAGE'),launcher=str(launcher)))
 save();original_init(self,boot_iso,work,evidence,tag,disk,live,capture_boot,boot_disk,launcher)
 if installed:assert str(iso) not in str(self.req('query-block'))
Guest.__init__=init
args=[str(iso) if a=='{ISO}' else a for a in job.get('args',[])];sys.argv=[str(script),*args]
namespace={};started=time.monotonic();save()
try:
 if installed:
  tree=ast.parse(script.read_text(),filename=str(script))
  class Identifiers(ast.NodeTransformer):
   def visit_Constant(self,node):
    if isinstance(node.value,str):
     value=re.sub(r'(?<![A-Za-z0-9_])disk([01])(?=s[0-9]|\b)',lambda m:'disk'+str(int(m[1])+1),node.value)
     if value!=node.value:changes.append(dict(line=node.lineno,before=node.value,after=value));node.value=value
    return node
  tree=Identifiers().visit(tree);ast.fix_missing_locations(tree);namespace={'__name__':'__main__','__file__':str(script),'__package__':None};exec(compile(tree,str(script),'exec'),namespace)
 else:namespace=runpy.run_path(str(script),run_name='__main__')
 assert boots,'No VM was launched; cannot issue a guest PASS'
 r['passed']=True
except SystemExit as exc:
 # usb_filesystem_matrix_guest intentionally exits zero after its final
 # filesystem/guard assertions. Require both boot evidence AND final passed
 # result, not merely an exit code. Nonzero exits remain failures.
 r['script_exit_code']=exc.code
 if exc.code in (None,0) and boots and job['script']=='usb_filesystem_matrix_guest.py':
  proofs=[]
  for directory in created:
   for p in directory.rglob('result.json'):
    try:proofs.append(json.loads(p.read_text()))
    except (OSError,ValueError):pass
  r['passed']=bool(proofs) and all(v.get('passed') is True for v in proofs)
  if not r['passed']:r['failure']='Zero exit without complete final passed results'
 else:r['failure']=repr(exc);traceback.print_exc()
except BaseException as exc:
 r['failure']=repr(exc);traceback.print_exc()
finally:
 for directory in created:
  for p in directory.rglob('*result*.json'):
   try:r['results'].append(dict(path=str(p),value=json.loads(p.read_text())))
   except (OSError,ValueError):pass
 for key in ['r','result','report']:
  value=namespace.get(key)
  if isinstance(value,dict):r['results'].append(dict(global_name=key,value=value))
 if any(v['value'].get('passed') is False for v in r['results']):r['passed']=False
 r['seconds']=round(time.monotonic()-started,3);r['created_work']=list(map(str,created));save()
 if clone:
  # Preserve observations/results/logs, not another multi-GiB disposable disk.
  import shutil
  shutil.rmtree(clone)
raise SystemExit(0 if r['passed'] else 1)
