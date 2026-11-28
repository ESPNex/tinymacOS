#!/usr/bin/env python3
"""Opt-in black-box gate with hash-pinned, unmodified Apple DMGs.
No Apple fonts installed or integrated; .pkg payloads are hashed, never run.
Usage: image8_real_apple_guest.py ISO CORPUS [--installed FIXTURE_JSON|--recovery FIXTURE_JSON]
Independent hashes must come from 7-Zip extraction (test-image8-real-apple.sh).
All media/screenshots are disposable external /var/tmp files.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile,time
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels,retail_guest
ROOT=Path(__file__).resolve().parents[1]
CASES=[('SF-Mono','6d4a0b78e3aacd06f913f642cead1c7db4af34ed48856d7171a2e0b55d9a7945','SF Mono Fonts.pkg','b0dff12597c87812c964d5888f55952030a268a2134689c817fef750dd77ef45'),('NY','1c2eedb4526cc0f326f8b7ea978f5a433756476a2c8c56072537608edb88f8f4','NY Fonts.pkg','c57c7330fd7eed38899f7fa568d5b55c895c3819c228efe04aa2bf38692d85ce')]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();corpus=Path(sys.argv[2]).resolve();mode='live';fixture=None
 if len(sys.argv)>3:
  assert sys.argv[3] in ('--installed','--recovery') and len(sys.argv)==5
  mode=sys.argv[3][2:];fixture=json.loads(Path(sys.argv[4]).read_text());assert fixture['passed'] and fixture['iso_sha256']==digest(iso)
 for name,sha,_,_ in CASES:assert digest(corpus/(name+'.dmg'))==sha
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 w=Path(tempfile.mkdtemp(prefix='tmc-real-apple-'+mode+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20)
 subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 for name,_,_,_ in CASES:subprocess.run(['mcopy','-i',str(fat),str(corpus/(name+'.dmg')),'::'+name+'.dmg'],check=True)
 # Deliberate DATA-fork bit flip in a separate copy, original remains intact.
 bad=w/'bad.dmg';data=bytearray((corpus/'SF-Mono.dmg').read_bytes());data[0]^=1;bad.write_bytes(data);subprocess.run(['mcopy','-i',str(fat),str(bad),'::bad.dmg'],check=True)
 disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out,fat.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);offset=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(offset);out.write(chunk)
   offset+=len(chunk)
 fat.unlink();before=digest(disk)
 launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=applebacking,format=raw,file='+str(disk))+' -device nvme,drive=applebacking,serial=REALAPPLE "$@"\n');launcher.chmod(0o755)
 result={'passed':False,'mode':mode,'iso_sha256':digest(iso),'work':str(w),'corpus':[dict(name=name+'.dmg',sha256=sha,independent_file=path,independent_file_sha256=expected) for name,sha,path,expected in CASES],'physical_hardware_tested':False,'fonts_installed':False,'checks':[],'timings':[]}
 print('WORK '+str(w),flush=True)
 class Installed(QA):initial='Fs2Install'
 class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
 gclass={'live':QA,'installed':Installed,'recovery':Recovery}[mode]
 work=Path(fixture['work']) if fixture else w
 kwargs=dict(live=True) if mode=='live' else dict(disk='target',boot_disk=True)
 backing='disk0s1' if mode=='live' else 'disk1s1';image='disk1' if mode=='live' else 'disk2'
 def command(g,line,expected,timeout=180):
  g.key('meta_l-k');g.cmd(line,expected,timeout=timeout);row={'command':line,'enter_to_pixels_seconds':round(g.last_command_seconds,3)};result['checks'].append(line);result['timings'].append(row);print('PASS',row,flush=True);(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
 try:
  with gclass(iso if mode=='live' else '/not-attached',work,ev,'real-apple-'+mode,launcher=launcher,**kwargs) as g:
   if mode=='live':g.enroll(name='AppleQA')
   elif mode=='installed':g.unlock()
   if mode=='recovery':
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,250));g.click(x+20,y+8)
   else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   g.visible('Sessione locale')
   for name,_,file,sha in CASES:
    source='/Volumes/'+backing+'/'+name+'.dmg'
    command(g,'hdiutil verify '+source,'Checksum data fork')
    command(g,'hdiutil attach '+source,'Immagine collegata in sola lettura.')
    command(g,'ls /Volumes/'+image+'s2',file)
    command(g,'shasum -a 256 "/Volumes/'+image+'s2/'+file+'"',sha)
    command(g,'umount '+backing,'Volume usato come sorgente')
    command(g,'hdiutil verify '+image,'Checksum data fork')
    command(g,'hdiutil detach '+image,'Immagine scollegata.')
   command(g,'hdiutil attach /Volumes/'+backing+'/bad.dmg','Checksum DMG non valido')
   command(g,'hdiutil info','Nessuna immagine collegata.')
   command(g,'off',None,timeout=30);g.p.wait(timeout=25)
  assert digest(disk)==before
  result.update(passed=True,backing_sha256_before=before,backing_sha256_after=digest(disk))
 except Exception as error:result['failure']=repr(error);raise
 finally:(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
 print('PASS real Apple DMGs '+mode,flush=True)
if __name__=='__main__':main()
