"""Focused native-Recovery continuation for four authored malformed Apple
volumes; all positive HFS/APFS hashes from the preceding Recovery VM are already
preserved. Tests only uncompleted refusal/no-publication checks, not a rerun.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
ROOT=Path('/home/user/tinymacOS')
class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();cases=['hfs-dirty.img','hfs-bad-node.img','apfs-bad-checksum.img','apfs-encrypted.img'];os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 w=Path(tempfile.mkdtemp(prefix='tmc-apple-negative-recovery-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20);subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 for n in cases:subprocess.run(['mcopy','-i',str(fat),str(fixtures/n),'::'+n],check=True)
 disk=w/'external.raw';m=bytearray(512);m[510:]=b'\x55\xaa';m[450]=12;struct.pack_into('<II',m,454,2048,(64<<20)//512)
 with disk.open('wb') as out,fat.open('rb') as src:
  out.write(m);out.truncate(65<<20);at=1<<20
  while chunk:=src.read(1<<20):
   if any(chunk):out.seek(at);out.write(chunk)
   at+=len(chunk)
 fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest();launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=appleNegative,format=raw,file='+str(disk))+' -device nvme,drive=appleNegative,serial=APPLENEGATIVE "$@"\n');launcher.chmod(0o755)
 result=dict(passed=False,mode='native Recovery',iso_sha256=hashlib.sha256(iso.read_bytes()).hexdigest(),fixture_sha256={n:hashlib.sha256((fixtures/n).read_bytes()).hexdigest() for n in cases},work=str(w),checks=[],backing_sha256_before=before,scope='Only four uncompleted malformed refusal cases after preserved standard Recovery positive paths; not a full Apple gate')
 def cmd(g,line,want):
  g.key('meta_l-k');g.cmd(line,want,timeout=180);result['checks'].append(dict(command=line,expected=want,seconds=round(g.last_command_seconds,3)));(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS',line,flush=True)
 try:
  with Recovery(iso,w,ev,'apple-standard-negative-recovery',live=True,launcher=launcher) as g:
   x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8);g.visible('Sessione locale')
   for n in cases:
    cmd(g,'hdiutil attach /Volumes/disk0s1/'+n,'Nessun filesystem navigabile supportato')
    cmd(g,'hdiutil info','Nessuna immagine collegata.')
   cmd(g,'off',None);g.p.wait(timeout=25)
  after=hashlib.sha256(disk.read_bytes()).hexdigest();assert before==after;result.update(passed=True,backing_sha256_after=after)
 finally:(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
 print('PASS focused malformed Apple Recovery refusals',flush=True)
if __name__=='__main__':main()
