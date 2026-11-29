#!/usr/bin/env python3
"""Actual Terminal + native USB input, live/optical Recovery APFS Fusion.
Authored raw paired Fusion/middle-tree layouts; no authentic/full-M8 claim.
Usage: apfs_fusion_guest.py ISO FIXTURE_ROOT [--recovery]
"""
from pathlib import Path
import os,sys,struct,subprocess,hashlib,tempfile,shlex,json,time
ROOT=Path('/home/user/tinymacOS');sys.path.insert(0,str(ROOT/'tests'))
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();recovery='--recovery' in sys.argv[3:];mode='optical-recovery' if recovery else 'live'
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 work=Path(tempfile.mkdtemp(prefix='tmc-authentic-sealed-'+mode+'-',dir='/var/tmp'));ev=work/'evidence';ev.mkdir();fat=work/'fat.img';fat.touch();os.truncate(fat,64<<20)
 subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 good=['mac-096-63034-082.dmg'];bad=[]
 for j,name in enumerate(good+bad):
  subprocess.run(['mcopy','-i',str(fat),str(fixtures/name),'::case'+str(j)+'.img'],check=True)
  partner=fixtures/(name+'.tier2')
  if partner.is_file():subprocess.run(['mcopy','-i',str(fat),str(partner),'::case'+str(j)+'.img.tier2'],check=True)

 disk=work/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out,fat.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);at=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(at);out.write(chunk)
   at+=len(chunk)
 fat.unlink();before=digest(disk)
 launcher=work/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=apfsadvanced,format=raw,file='+str(disk))+' -device nvme,drive=apfsadvanced,serial=APFSADVANCED "$@"\n');launcher.chmod(0o755)
 class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
 reference=json.loads((fixtures/'sealed-reference-cases.json').read_text())[0];expected=reference['sha256']
 result=dict(passed=False,release_ready=False,mode=mode,iso_sha256=digest(iso),work=str(work),backing_sha256_before=before,fixtures={n:digest(fixtures/n) for n in good+bad+[n+'.tier2' for n in good+bad if (fixtures/(n+'.tier2')).is_file()]},checks=[],scope='Genuine macOS13.5 sealed AppCryptex: native image attach/list/compressed file hash/source pin/detach; host full external-anchor audit separate; NOT guest full seal/Image4 policy/Fusion/hardware/full M8')
 def cmd(g,line,want):
  g.visible('Sessione locale',180,faces=(0,));g.key('meta_l-k');g.cmd(line,want,timeout=180);result['checks'].append(dict(command=line,expected=want,seconds=round(g.last_command_seconds,3)));print('PASS',line,flush=True)
 print('WORK '+str(work),flush=True)
 try:
  with (Recovery if recovery else QA)(iso,work,ev,'authentic-sealed',live=True,launcher=launcher) as g:
   if not recovery:g.enroll(name='RealSealedQA')
   if recovery:
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
   else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   g.visible('Sessione locale')
   for j,name in enumerate(good):
    cmd(g,'hdiutil attach /Volumes/disk0s1/case'+str(j)+'.img','Immagine collegata in sola lettura.')
    cmd(g,'ls /Volumes/disk1s1/AppCryptex','System')
    cmd(g,'shasum -a 256 "/Volumes/disk1s1/AppCryptex/'+reference['path']+'"',expected)
    cmd(g,'umount disk0s1','Volume usato come sorgente')
    cmd(g,'hdiutil detach disk1','Immagine scollegata.')
   for j,name in enumerate(bad,len(good)):
    cmd(g,'hdiutil attach /Volumes/disk0s1/case'+str(j)+'.img','Nessun filesystem navigabile supportato')
    cmd(g,'hdiutil info','Nessuna immagine collegata.')
   g.cmd('off');g.p.wait(timeout=25)
  result['backing_sha256_after']=digest(disk);assert result['backing_sha256_after']==before;result['passed']=True
 except Exception as error:result['failure']=repr(error);raise
 finally:(work/'result.json').write_text(json.dumps(result,indent=2)+'\n')
if __name__=='__main__':main()
