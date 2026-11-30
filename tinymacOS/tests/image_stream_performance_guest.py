#!/usr/bin/env python3
"""Five actual attach/read/warm-read/detach samples per codec in one retail VM.
Independent encoder fixtures. Host Enter-to-exact-pixels includes QMP, capture,
matching and .2s key-return gap; excludes typing. Not decoder-only CPU time,
physical latency, true disk cold-cache or a baseline speedup comparison.
"""
from pathlib import Path
import hashlib,json,os,shlex,statistics,struct,subprocess,sys,tempfile,time
from image8_manager_guest import QA,ROOT

def digest(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();output=Path(sys.argv[3]).resolve();assert output.is_relative_to('/var/tmp');output.parent.mkdir(parents=True,exist_ok=True)
 w=Path(tempfile.mkdtemp(prefix='tmc-stream-perf-guest-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();os.environ.update(TMC_MEM='768',TMC_SMP='2',TMC_POINTER='tablet')
 codecs=['adc','zlib','bzip','xz','lzfse'];expected=(fixtures/'bulk.sha256').read_text().strip();fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20);subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
 for name in codecs:subprocess.run(['mcopy','-i',str(fat),str(fixtures/(name+'.dmg')),'::'+name+'.dmg'],check=True)
 disk=w/'external.raw';mbr=bytearray(512);mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512);mbr[510:]=b'\x55\xaa'
 with disk.open('wb') as f,fat.open('rb') as src:f.write(mbr);f.truncate(65<<20);f.seek(1<<20);f.write(src.read())
 fat.unlink();before=digest(disk);launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=perfbacking,format=raw,file='+str(disk))+' -device nvme,drive=perfbacking,serial=STREAMPERF "$@"\n');launcher.chmod(0o755)
 r=dict(passed=False,scope=__doc__,work=str(w),iso_sha256=digest(iso),backing_sha256_before=before,fixture_sha256={c:digest(fixtures/(c+'.dmg')) for c in codecs},expected_payload_sha256=expected,samples=[],configuration=dict(accel='TCG',smp=2,ram_mib=768,storage='NVMe FAT32 file-backed',input='xHCI keyboard/tablet'),p95_note='n5 nearest-rank empirical p95=max, weak tail estimate; decoder-cold means newly attached manager state, not host OS page-cache drop')
 def save():output.write_text(json.dumps(r,indent=2)+'\n')
 save();print('WORK',w,flush=True)
 try:
  with QA(iso,w,ev,'stream-perf',live=True,launcher=launcher) as g:
   g.enroll('StreamPerf');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale')
   def command(line,expect):
    g.key('meta_l-k');g.cmd(line,expect,timeout=180);return round(g.last_command_seconds,6)
   for codec in codecs:
    for sample in range(1,6):
     row=dict(codec=codec,sample=sample)
     row['attach_seconds']=command('hdiutil attach /Volumes/disk0s1/'+codec+'.dmg','Immagine collegata in sola lettura.')
     row['first_full_read_seconds']=command('shasum -a 256 /Volumes/disk1s1/bulk.bin',expected)
     row['warm_full_read_seconds']=command('shasum -a 256 /Volumes/disk1s1/bulk.bin',expected)
     row['detach_seconds']=command('hdiutil detach disk1','Immagine scollegata.')
     r['samples'].append(row);save();print('PASS',row,flush=True)
   command('hdiutil info','Nessuna immagine collegata.');command('off',None);g.p.wait(timeout=25)
  r['backing_sha256_after']=digest(disk);assert r['backing_sha256_after']==before
  r['summary']={}
  for c in codecs:
   group=[x for x in r['samples'] if x['codec']==c];assert len(group)==5
   r['summary'][c]={k:dict(n=5,median=statistics.median(v),p95_nearest_rank=max(v),maximum=max(v)) for k in group[0] if k.endswith('_seconds') and (v:=[x[k] for x in group])}
  r['passed']=True
 except Exception as e:r['failure']=repr(e);raise
 finally:save()
if __name__=='__main__':main()
