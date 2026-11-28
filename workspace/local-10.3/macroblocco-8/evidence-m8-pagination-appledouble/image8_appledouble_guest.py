#!/usr/bin/env python3
"""Focused live/optical-Recovery AppleDouble gate, actual USB keyboard/pixels.
Authored NDIF fixture envelopes; not an authentic historic AppleDouble corpus.
Usage: image8_appledouble_guest.py ISO FIXTURES [--recovery]
"""
from pathlib import Path
import os,sys,struct,subprocess,hashlib,tempfile,shlex,json,time
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels
ROOT=Path(__file__).resolve().parents[1]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();recovery='--recovery' in sys.argv[3:];mode='optical-recovery' if recovery else 'live'
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 work=Path(tempfile.mkdtemp(prefix='tmc-appledouble-'+mode+'-',dir='/var/tmp'));ev=work/'evidence';ev.mkdir();fat=work/'fat.img';fat.touch();os.truncate(fat,64<<20)
 subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 good=['._double-'+m+'-v'+str(v)+'.img' for m in ['raw','adc'] for v in [1,2]];bad=['._double-bad-'+k+'.img' for k in ['version','duplicate','data-entry','bounds','overlap','map']]+['._double-missing.img']
 for j,name in enumerate(good+bad):
  subprocess.run(['mcopy','-i',str(fat),str(fixtures/name),'::._case'+str(j)+'.img'],check=True)
  data=fixtures/name[2:]
  if data.is_file():subprocess.run(['mcopy','-i',str(fat),str(data),'::case'+str(j)+'.img'],check=True)
 disk=work/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out,fat.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);offset=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(offset);out.write(chunk)
   offset+=len(chunk)
 fat.unlink();before=digest(disk)
 launcher=work/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=appledouble,format=raw,file='+str(disk))+' -device nvme,drive=appledouble,serial=MBINARY "$@"\n');launcher.chmod(0o755)
 class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
 result=dict(passed=False,release_ready=False,mode=mode,iso_sha256=digest(iso),work=str(work),backing_sha256_before=before,fixtures={n:digest(fixtures/n) for n in good+bad},checks=[],scope='Explicit AppleDouble v1/v2 stored+ADC pairing through two pinned ordinary files; malformed/missing companions refused; not complete Apple/M8 acceptance')
 def cmd(g,line,expected):
  g.visible('Sessione locale',180,faces=(0,));g.key('meta_l-k');g.cmd(line,expected,timeout=180);result['checks'].append(dict(command=line,expected=expected,seconds=round(g.last_command_seconds,3)));print('PASS',line,flush=True)
 print('WORK '+str(work),flush=True)
 try:
  with (Recovery if recovery else QA)(iso,work,ev,'appledouble',live=True,launcher=launcher) as g:
   if not recovery:g.enroll(name='AppleDoubleQA')
   if recovery:
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
   else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   g.visible('Sessione locale')
   for j,name in enumerate(good):
    cmd(g,'hdiutil attach /Volumes/disk0s1/._case'+str(j)+'.img','Immagine collegata in sola lettura.')
    cmd(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
    cmd(g,'umount disk0s1','Volume usato come sorgente')
    cmd(g,'hdiutil verify disk1','Checksum assente')
    cmd(g,'hdiutil detach disk1','Immagine scollegata.')
   for j,name in enumerate(bad,len(good)):
    cmd(g,'hdiutil attach /Volumes/disk0s1/._case'+str(j)+'.img','Contenitore non supportato o corrotto' if '-bad-map.' in name else 'Sorgente non disponibile')
    cmd(g,'hdiutil info','Nessuna immagine collegata.')
   g.cmd('off');g.p.wait(timeout=25)
  result['backing_sha256_after']=digest(disk);assert result['backing_sha256_after']==before;result['passed']=True
 except Exception as error:result['failure']=repr(error);raise
 finally:(work/'result.json').write_text(json.dumps(result,indent=2)+'\n')
if __name__=='__main__':main()
