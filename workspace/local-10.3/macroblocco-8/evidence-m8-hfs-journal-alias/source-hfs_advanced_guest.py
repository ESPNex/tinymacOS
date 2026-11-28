#!/usr/bin/env python3
"""Actual Terminal + native USB input, live/optical Recovery advanced HFS.
Authored HFS+ journals and AliasRecord v2; no authentic-corpus/full-M8 claim.
Usage: hfs_advanced_guest.py ISO FIXTURE_ROOT [--recovery]
"""
from pathlib import Path
import os,sys,struct,subprocess,hashlib,tempfile,shlex,json,time
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tests'))
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();recovery='--recovery' in sys.argv[3:];mode='optical-recovery' if recovery else 'live'
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 work=Path(tempfile.mkdtemp(prefix='tmc-hfs-advanced-'+mode+'-',dir='/var/tmp'));ev=work/'evidence';ev.mkdir();fat=work/'fat.img';fat.touch();os.truncate(fat,64<<20)
 subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 good=['journal-fixtures/journal-le-512-wrap.img','journal-fixtures/journal-be-4096-wrap.img','journal-fixtures/journal-partial-overlap.img','alias-fixtures/aliases.img'];bad=['journal-fixtures/bad-journal-checksum.img','journal-fixtures/bad-block-data-checksum.img','journal-fixtures/bad-incomplete.img']
 for j,name in enumerate(good+bad):subprocess.run(['mcopy','-i',str(fat),str(fixtures/name),'::case'+str(j)+'.img'],check=True)
 disk=work/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out,fat.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);at=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(at);out.write(chunk)
   at+=len(chunk)
 fat.unlink();before=digest(disk)
 launcher=work/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=hfsadvanced,format=raw,file='+str(disk))+' -device nvme,drive=hfsadvanced,serial=HFSADVANCED "$@"\n');launcher.chmod(0o755)
 class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
 expected=hashlib.sha256(bytes((j*17+23)&255 for j in range(70123))).hexdigest()
 result=dict(passed=False,release_ready=False,mode=mode,iso_sha256=digest(iso),work=str(work),backing_sha256_before=before,fixtures={n:digest(fixtures/n) for n in good+bad},checks=[],scope='Committed internal JNLx RO overlay (both endian,512/4096 journal units,wrap/partial overlap) and contained Finder AliasRecord v2, on FAT32/NVMe; not authentic corpus/physical/installed/full M8')
 def cmd(g,line,want):
  g.visible('Sessione locale',180,faces=(0,));g.key('meta_l-k');g.cmd(line,want,timeout=180);result['checks'].append(dict(command=line,expected=want,seconds=round(g.last_command_seconds,3)));print('PASS',line,flush=True)
 print('WORK '+str(work),flush=True)
 try:
  with (Recovery if recovery else QA)(iso,work,ev,'hfs-advanced',live=True,launcher=launcher) as g:
   if not recovery:g.enroll(name='HfsAdvancedQA')
   if recovery:
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
   else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   g.visible('Sessione locale')
   for j,name in enumerate(good):
    cmd(g,'hdiutil attach /Volumes/disk0s1/case'+str(j)+'.img','Immagine collegata in sola lettura.')
    cmd(g,'cat /Volumes/disk1s1/hello.txt','APPLE_VOLUME_PROOF')
    if j==3:
     for path in ['alias-file','alias-folder/inside.txt','alias-chain','alias-unicode','alias-symlink']:cmd(g,'shasum -a 256 /Volumes/disk1s1/'+path,expected)
    else:cmd(g,'shasum -a 256 /Volumes/disk1s1/Documenti/inside.txt',expected)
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
