"""Current-ISO focused guest coverage for standard Apple RO edge paths absent
from the completed journal/alias-specific VM family. Authored fixture media,
not authentic Mac corpus or full Apple gate certification. Exercises ordinary
HFS+/HFSX, directory-hardlink indirection/private catalogue, contained symlink,
inline decmpfs content, APFS ordinary and multi-node B-tree, plus malformed
refusal. All original expected byte digests are computed independently here.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile,time
from image8_manager_guest import QA
from boot_recovery import RecoveryKey
import pixels
ROOT=Path('/home/user/tinymacOS')
class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
def digest(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();mode=sys.argv[3] if len(sys.argv)>3 else 'live';assert mode in ('live','installed','recovery')
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 data=bytes((j*17+23)&255 for j in range(70123));payload=hashlib.sha256(data).hexdigest();w=Path(tempfile.mkdtemp(prefix='tmc-apple-standard-'+mode+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20);subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 names=['hfsplus.img','hfsx.img','hfs-directory-links.img','hfs-dirty.img','hfs-bad-node.img','apfs.img','apfs-branch.img','apfs-bad-checksum.img','apfs-encrypted.img']
 for name in names:subprocess.run(['mcopy','-i',str(fat),str(fixtures/name),'::'+name],check=True)
 disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out, fat.open('rb') as source:
  out.write(mbr);out.truncate(65<<20);at=1<<20
  while chunk:=source.read(1<<20):
   if any(chunk):out.seek(at);out.write(chunk)
   at+=len(chunk)
 fat.unlink();before=digest(disk);launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=appleStandard,format=raw,file='+str(disk))+' -device nvme,drive=appleStandard,serial=APPLESTANDARD "$@"\n');launcher.chmod(0o755)
 result=dict(passed=False,mode=mode,iso_sha256=digest(iso),fixture_sha256={n:digest(fixtures/n) for n in names},expected_payload_sha256=payload,work=str(w),backing_sha256_before=before,checks=[],scope='Focused standard authored HFS+/HFSX/APFS VM paths; not full APPLE-01/02/04/05 and not authentic Apple corpus')
 def cmd(g,line,want,timeout=180):
  g.key('meta_l-k');g.cmd(line,want,timeout=timeout);result['checks'].append(dict(command=line,expected=want,seconds=round(g.last_command_seconds,3)));(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS',line,flush=True)
 print('WORK',w,flush=True)
 try:
  gclass=Recovery if mode=='recovery' else QA
  with gclass(iso,w,ev,'apple-standard-'+mode,live=True,launcher=launcher) as g:
   if mode in ('live','installed'):g.enroll(name='AppleStandardQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret')
   else:
    x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
   g.visible('Sessione locale')
   casefold_only='--casefold-only' in sys.argv[4:]
   if casefold_only:
    # ASCII-only filename casing avoids both host Unicode-keyboard limits and
    # guest-shell command substitutions. The authored fixtures include hello.txt.
    # HFS+ must resolve the uppercase variant to exact content; HFSX must reject
    # it (reported through the terminal's ordinary $? status expansion).
    cmd(g,'hdiutil attach /Volumes/disk0s1/hfsplus.img','Immagine collegata in sola lettura.')
    cmd(g,'shasum -a 256 /Volumes/disk1s1/HELLO.TXT',hashlib.sha256(b'APPLE_VOLUME_PROOF\n').hexdigest())
    cmd(g,'umount disk0s1','Volume usato come sorgente');cmd(g,'hdiutil detach disk1','Immagine scollegata.')
    cmd(g,'hdiutil attach /Volumes/disk0s1/hfsx.img','Immagine collegata in sola lettura.')
    # In HFSX the case-mismatched ASCII path is rejected, with a diagnostic
    # and nonzero status; no shell "test" builtin or Unicode keystrokes needed.
    cmd(g,'ls /Volumes/disk1s1/HELLO.TXT','verifica percorso')
    cmd(g,'echo $?','1')
    cmd(g,'umount disk0s1','Volume usato come sorgente');cmd(g,'hdiutil detach disk1','Immagine scollegata.')
   else:
    upper='HELLO.TXT'
    positives=[('hfsplus.img','/café.txt'),('hfsplus.img','/Documenti/inside.txt'),('hfsplus.img','/compressed'),('hfsplus.img','/link'),('hfsx.img','/café.txt'),('hfs-directory-links.img','/TimeMachine/inside.txt'),('apfs.img','/Test APFS/café.txt'),('apfs.img','/Test APFS/Documenti/inside.txt'),('apfs.img','/Test APFS/compressed'),('apfs.img','/Test APFS/link'),('apfs-branch.img','/Test APFS/café.txt'),('apfs-branch.img','/Test APFS/compressed')]
    for index,(image,path) in enumerate(positives):
     cmd(g,'hdiutil attach /Volumes/disk0s1/'+image,'Immagine collegata in sola lettura.')
     target='/Volumes/disk1s1'+path
     cmd(g,'shasum -a 256 "'+target+'"',payload)
     if image=='hfs-directory-links.img':
      hidden='test -e "/Volumes/disk1s1/.HFS+ Private Directory Data"$\'\\r\'/dir_456/inside.txt && echo PRIVATE_LEAK || echo PRIVATE_HIDDEN'
      cmd(g,hidden,'PRIVATE_HIDDEN')
     cmd(g,'umount disk0s1','Volume usato come sorgente');cmd(g,'hdiutil detach disk1','Immagine scollegata.')
    # Use the guest shell's supported commands only. The expected hash and
    # exit status are absent from the typed command, avoiding echo false-PASS.
    cmd(g,'hdiutil attach /Volumes/disk0s1/hfsplus.img','Immagine collegata in sola lettura.')
    cmd(g,'shasum -a 256 /Volumes/disk1s1/'+upper,hashlib.sha256(b'APPLE_VOLUME_PROOF\n').hexdigest())
    cmd(g,'umount disk0s1','Volume usato come sorgente');cmd(g,'hdiutil detach disk1','Immagine scollegata.')
    cmd(g,'hdiutil attach /Volumes/disk0s1/hfsx.img','Immagine collegata in sola lettura.')
    cmd(g,'ls /Volumes/disk1s1/'+upper,'verifica percorso')
    cmd(g,'echo $?','1')
    cmd(g,'umount disk0s1','Volume usato come sorgente');cmd(g,'hdiutil detach disk1','Immagine scollegata.')
    for image in ['hfs-dirty.img','hfs-bad-node.img','apfs-bad-checksum.img','apfs-encrypted.img']:
     cmd(g,'hdiutil attach /Volumes/disk0s1/'+image,'Nessun filesystem navigabile supportato')
     cmd(g,'hdiutil info','Nessuna immagine collegata.')
   cmd(g,'off',None,timeout=30);g.p.wait(timeout=25)
  after=digest(disk);assert before==after;result.update(passed=True,backing_sha256_after=after);print('PASS APPLE standard focused '+mode,flush=True)
 except Exception as e:result['failure']=repr(e);raise
 finally:(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
if __name__=='__main__':main()
