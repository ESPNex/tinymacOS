#!/usr/bin/env python3
"""Real live/optical Recovery USB-keyboard gate: named NTFS DATA image backing.
Usage: image8_ntfs_stream_guest.py ISO FIXTURES [--recovery]
Independent mkntfs/ntfscp carrier. Disposable disks/screenshots outside workspace.
"""
from pathlib import Path
import os,sys,struct,subprocess,hashlib,tempfile,shlex,json
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels
ROOT=Path(__file__).resolve().parents[1]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def run(*args):subprocess.run(args,check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();recovery='--recovery' in sys.argv[3:];mode='optical-recovery' if recovery else 'live'
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme',LC_ALL='C.UTF-8')
 w=Path(tempfile.mkdtemp(prefix='tmc-ntfs-ads-'+mode+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();ntfs=w/'ntfs.img';ntfs.touch();os.truncate(ntfs,64<<20);run('mkntfs','-F','-Q',str(ntfs))
 base=w/'base';base.write_bytes(b'UNNAMED_BASE_ISOLATED\n');note=w/'note';note.write_bytes(b'RESIDENT_NAMED_DATA_EXACT\n')
 run('ntfscp',str(ntfs),str(base),'/carrier.bin');run('ntfscp','-N','note',str(ntfs),str(note),'/carrier.bin');run('ntfscp','-N','image',str(ntfs),str(fixtures/'ndif-raw-macbinary1.bin'),'/carrier.bin')
 reference=w/'independent.bin'
 with reference.open('wb') as f:subprocess.run(['ntfscat','-n','image',str(ntfs),'/carrier.bin'],check=True,stdout=f)
 assert digest(reference)==digest(fixtures/'ndif-raw-macbinary1.bin')
 disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=7;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out,ntfs.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);offset=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(offset);out.write(chunk)
   offset+=len(chunk)
 ntfs.unlink();before=digest(disk)
 launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=adsbacking,format=raw,file='+str(disk))+' -device nvme,drive=adsbacking,serial=NTFSADS "$@"\n');launcher.chmod(0o755)
 class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
 result=dict(passed=False,release_ready=False,mode=mode,iso_sha256=digest(iso),work=str(w),backing_sha256_before=before,checks=[],scope='Named DATA stat/open/read + ImageSource attach/verify/pin/detach in actual guest; RO selectors only, not complete NTFS/M8/Windows/physical acceptance')
 def cmd(g,line,expected):
  g.visible('Sessione locale',180,faces=(0,));g.key('meta_l-k');g.cmd(line,expected,timeout=180);result['checks'].append(dict(command=line,expected=expected,seconds=round(g.last_command_seconds,3)));print('PASS',line,flush=True);(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
 print('WORK '+str(w),flush=True)
 try:
  with (Recovery if recovery else QA)(iso,w,ev,'ntfs-ads',live=True,launcher=launcher) as g:
   if not recovery:g.enroll(name='NTFSQA')
   if recovery:
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
   else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   g.visible('Sessione locale')
   cmd(g,'cat /Volumes/disk0s1/carrier.bin','UNNAMED_BASE_ISOLATED')
   cmd(g,'cat /Volumes/disk0s1/carrier.bin:note','RESIDENT_NAMED_DATA_EXACT')
   cmd(g,'cat /Volumes/disk0s1/carrier.bin:note:$DATA','RESIDENT_NAMED_DATA_EXACT')
   for selector in [':image',':image:$DATA']:
    cmd(g,'hdiutil attach /Volumes/disk0s1/carrier.bin'+selector,'Immagine collegata in sola lettura.')
    cmd(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
    cmd(g,'umount disk0s1','Volume usato come sorgente')
    cmd(g,'hdiutil verify disk1','Checksum assente')
    cmd(g,'hdiutil detach disk1','Immagine scollegata.')
   cmd(g,'cat /Volumes/disk0s1/carrier.bin','UNNAMED_BASE_ISOLATED')
   cmd(g,'umount disk0s1','Volume smontato')
   g.cmd('off');g.p.wait(timeout=25)
  result['backing_sha256_after']=digest(disk);assert result['backing_sha256_after']==before;result['passed']=True
 except Exception as error:result['failure']=repr(error);raise
 finally:(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
if __name__=='__main__':main()
