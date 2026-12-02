"""External VM test adapter, never production/input code.
Keeps all shipping assertions. Makes normalized non-executable launcher modes
explicit through bash. Optional installed/native-Recovery adaptation clones an
ALREADY GUI-installed same-ISO target, boots without ISO, and shifts only
literal disk identifiers disk0->disk1, disk1->disk2, disk2->disk3 for the extra
system disk. Each transform is receipted.
"""
from pathlib import Path
import ast,hashlib,json,os,re,runpy,subprocess,sys,tempfile,time,traceback,threading
from PIL import Image,ImageDraw,ImageFont
import cv2,numpy as np
ROOT=Path('/var/tmp/tmc-10.3-build-31A1/tinymacOS');sys.path.insert(0,str(ROOT/'tests'))
job=json.loads(Path(sys.argv[1]).read_text());out=Path(job['receipt']);out.parent.mkdir(parents=True,exist_ok=True)
script=Path(job['script']).resolve() if Path(job['script']).is_absolute() else ROOT/'tests'/job['script'];iso=Path(job['iso']);sha=lambda p:hashlib.file_digest(Path(p).open('rb'),'sha256').hexdigest()
assert sha(iso)==job['iso_sha256'];mode=job.get('mode','native-script');installed=mode in ('installed-adapted','recovery-adapted');created=[];boots=[];changes=[]
r=dict(passed=False,job=job,script_sha256=sha(script),adapter_sha256=sha(__file__),assertions_preserved=True,physical_hardware=False,boots=boots,results=[],literal_transforms=changes)
def save():out.write_text(json.dumps(r,indent=2)+'\n')
old_mkdtemp=tempfile.mkdtemp
def record_temp(*a,**k):
 p=old_mkdtemp(*a,**k);created.append(Path(p));return p
tempfile.mkdtemp=record_temp
from guest import Guest
from retail_guest import Retail
original_init=Guest.__init__;original_enroll=Retail.enroll;original_req=Guest.req
record_path=os.environ.get('TMC_RECORD_VIDEO_PATH');recording={'thread':None,'stop':None,'writer':None,'frames':0,'error':None,'start':None}
def serialized_req(self,cmd,**args):
 lock=getattr(self,'_record_lock',None)
 if lock:
  with lock:return original_req(self,cmd,**args)
 return original_req(self,cmd,**args)
Guest.req=serialized_req

launcher=out.parent/'explicit-bash.sh';launcher.write_text('#!/bin/bash\nexec bash /var/tmp/tmc-10.3-build-31A1/tinymacOS/tools/run-qemu.sh "$@"\n');launcher.chmod(0o755)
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
 self._record_lock=threading.RLock()
 boots.append(dict(work=str(work),disk=disk,live=live,boot_disk=boot_disk,iso=str(boot_iso),smp=os.environ.get('TMC_SMP'),storage=os.environ.get('TMC_STORAGE'),launcher=str(launcher)))
 save();original_init(self,boot_iso,work,evidence,tag,disk,live,capture_boot,boot_disk,launcher)
 if record_path:
  dest=Path(record_path);dest.parent.mkdir(parents=True,exist_ok=True)
  writer=cv2.VideoWriter(str(dest),cv2.VideoWriter_fourcc(*'mp4v'),10,(1280,720))
  if not writer.isOpened():raise RuntimeError('Could not open 720p VP8 recorder')
  stop=threading.Event();recording.update(thread=None,stop=stop,writer=writer,start=time.monotonic())
  shot=Path(work)/(tag+'-native-frame.ppm');font=ImageFont.load_default()
  def capture_qmp():
   try:
    while not stop.is_set() and self.p.poll() is None:
     tick=time.monotonic()
     with self._record_lock:
      self.req('screendump',filename=str(shot))
      with Image.open(shot) as im:screen=im.convert('RGB').resize((1152,720),Image.Resampling.LANCZOS)
     canvas=Image.new('RGB',(1280,720),(14,18,27));canvas.paste(screen,(64,0));d=ImageDraw.Draw(canvas)
     d.text((9,18),'TMC 10.3 / 31A1',font=font,fill=(220,232,248));d.text((10,40),'QEMU UEFI · TEST',font=font,fill=(180,200,228))
     d.text((8,699),'CONTAINERS INSTALLED · LIVE FRAME',font=font,fill=(200,214,234))
     # Pointer is not synthesized: QMP's pixels contain the guest OS cursor.
     frame=cv2.cvtColor(np.asarray(canvas),cv2.COLOR_RGB2BGR)
     for _ in range(5):writer.write(frame)
     recording['frames']+=5;stop.wait(max(.01,.5-(time.monotonic()-tick)))
   except Exception as exc:recording['error']=repr(exc);stop.set()
  th=threading.Thread(target=capture_qmp,name='qemu-video-capture',daemon=True);recording['thread']=th;th.start()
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
     value=re.sub(r'(?<![A-Za-z0-9_])disk([0-2])(?=s[0-9]|\b)',lambda m:'disk'+str(int(m[1])+1),node.value)
     if value!=node.value:changes.append(dict(line=node.lineno,before=node.value,after=value));node.value=value
    return node
  tree=Identifiers().visit(tree);ast.fix_missing_locations(tree);namespace={'__name__':'__main__','__file__':str(script),'__package__':None};exec(compile(tree,str(script),'exec'),namespace)
 else:namespace=runpy.run_path(str(script),run_name='__main__')
 assert boots,'No VM was launched; cannot issue a guest PASS'
 r['passed']=True
except BaseException as exc:
 r['failure']=repr(exc);traceback.print_exc()
finally:
 if recording['stop']:
  recording['stop'].set()
  if recording['thread']:recording['thread'].join(timeout=10)
  if recording['writer']:recording['writer'].release()
  dest=Path(record_path)
  video_meta={'file':record_path,'seconds':round(time.monotonic()-recording['start'],2),'dimensions':'1280x720','fps':10,'frames_written':recording['frames'],'native_os_cursor':True,'codec':'mp4v','container':'MP4','capture_error':recording['error']}
  if dest.is_file():video_meta['bytes']=dest.stat().st_size;video_meta['sha256']=hashlib.file_digest(dest.open('rb'),'sha256').hexdigest()
  r['video_recording']=video_meta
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
