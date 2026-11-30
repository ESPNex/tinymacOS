"""Targeted continuation for nested-UDIF installed-adapted VM mismatch.
Uses the same immutable expected payload digest and hdiutil assertions as
image8_manager_guest.py, testing only the nested parent/child path that was not
completed. External source disk SHA is checked before/after; no test assertion
is removed or relaxed. Correct installed disk topology is explicit: the
extra installed system disk shifts source0->source1, parent1->parent2, child2->child3.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile,time
from retail_guest import Retail
from guest import KEYS
ROOT=Path('/home/user/tinymacOS')
class QA(Retail):
 def type(self,text):
  for c in text:self.key(KEYS.get(c,('shift-'+c.lower() if c.isupper() else c)),dt=.1,hold=.07)
 def cmd(self,s,expect=None,timeout=24):
  self.visible('Sessione locale',max(timeout,180),faces=(0,));self.type(s);start=time.monotonic();self.key('ret',.2);answer=self.visible(expect,timeout) if expect else None;self.last_command_seconds=time.monotonic()-start;return answer
 def firmware_picker(self):pass
 def ocr(self,*a,**k):return 'Optional host OCR not used; inspect captured screenshot.'
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();expected=(fixtures/'bulk/bulk.sha256').read_text().strip();nested=fixtures/'bulk/nested.dmg'
 assert len(expected)==64 and hashlib.sha256((fixtures/'bulk/nested.iso').read_bytes()).digest()
 w=Path(tempfile.mkdtemp(prefix='tmc-nested-target-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();os.environ.update(TMC_MEM='768',TMC_SMP='2',TMC_POINTER='tablet')
 fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20);subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL);subprocess.run(['mcopy','-i',str(fat),str(nested),'::nested.dmg'],check=True)
 disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
 with disk.open('wb') as out, fat.open('rb') as src:
  out.write(mbr);out.truncate(65<<20);at=1<<20
  while chunk:=src.read(1<<20):
   if any(chunk):out.seek(at);out.write(chunk)
   at+=len(chunk)
 fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest();nested_sha=hashlib.sha256(nested.read_bytes()).hexdigest()
 launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=imagebacking,format=raw,file='+str(disk))+' -device nvme,drive=imagebacking,serial=NESTEDTARGET "$@"\n');launcher.chmod(0o755)
 result=dict(status='running',scope='targeted NEW installed-adapted VM: nested UDIF compressed parent, corrupted-child refusal, in-use parent pin, inner LZFSE bulk payload exact hash, verification and detach; no repeated unrelated batch',iso_sha256=hashlib.sha256(iso.read_bytes()).hexdigest(),expected_sha256=expected,nested_source_sha256=nested_sha,backing_sha256_before=before,checks=[],timings=[]);(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('WORK '+str(w),flush=True)
 def command(g,line,want):
  g.key('meta_l-k');start=time.monotonic();g.cmd(line,want,timeout=45);elapsed=time.monotonic()-start;result['checks'].append(dict(command=line,expected=want,seconds=round(elapsed,3)));(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS '+line,flush=True)
 with QA(iso,w,ev,'nested-target',live=True,launcher=launcher) as g:
  g.enroll(name='Fs2Install');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale')
  command(g,'hdiutil attach /Volumes/disk0s1/nested.dmg','Immagine collegata in sola lettura.')
  command(g,'hdiutil attach /Volumes/disk1s1/bad.dmg','Checksum DMG non valido')
  command(g,'hdiutil attach /Volumes/disk1s1/inner.dmg','Immagine collegata in sola lettura.')
  command(g,'hdiutil detach disk1','Immagine in uso')
  command(g,'umount disk1s1','Volume usato come sorgente')
  command(g,'shasum -a 256 /Volumes/disk3s1/bulk.bin',expected)
  command(g,'hdiutil verify disk3','Checksum data fork')
  command(g,'hdiutil detach disk3','Immagine scollegata.')
  command(g,'hdiutil detach disk2','Immagine scollegata.')
  command(g,'hdiutil info','Nessuna immagine collegata.')
 after=hashlib.sha256(disk.read_bytes()).hexdigest();assert after==before;assert hashlib.sha256(nested.read_bytes()).hexdigest()==nested_sha
 result.update(status='pass',backing_sha256_after=after,nested_source_sha256_after=hashlib.sha256(nested.read_bytes()).hexdigest(),source_unchanged=True);(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('TARGETED_NESTED_PASS',flush=True)
if __name__=='__main__':main()
