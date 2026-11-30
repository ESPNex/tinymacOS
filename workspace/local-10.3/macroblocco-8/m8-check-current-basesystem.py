"""Independent same-ISO BaseSystem extraction/decoding/readback for FINAL-01.
No product image parser, no install/recovery boot claim, no generated media in
persisted workspace. Run only outside isolated guest latency measurements.
"""
from pathlib import Path
import hashlib,json,subprocess,sys,struct,tempfile
iso,build,output=map(lambda s:Path(s).resolve(),sys.argv[1:4]);assert output.is_relative_to('/var/tmp');output.parent.mkdir(parents=True,exist_ok=True)
w=Path(tempfile.mkdtemp(prefix='tmc-current-basesystem-',dir='/var/tmp'));dmg=w/'BaseSystem.dmg';raw=w/'decoded.raw'
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def command(args):return subprocess.run(list(map(str,args)),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,check=True).stdout
before=sha(iso);r=dict(passed=False,scope=__doc__,work=str(w),iso_sha256=before,files=[])
try:
 command(['xorriso','-osirrox','on','-indev',iso,'-extract','/Recovery/BaseSystem.dmg',dmg])
 info=json.loads(command(['qemu-img','info','--output=json',dmg]));assert info['format']=='dmg'
 command(['qemu-img','convert','-f','dmg','-O','raw',dmg,raw]);data=dmg.read_bytes();assert data[-512:-508]==b'koly';at,n=struct.unpack_from('>QQ',data,len(data)-512+24)
 assert raw.stat().st_size==info['virtual-size']==n;assert raw.read_bytes()==data[at:at+n]
 for name,expected in [('RECOVERY.ELF',build/'RecoveryKernel.elf'),('RECOVERY.VOL',build/'System-recovery.vol')]:
  p=w/name;command(['mcopy','-i',raw,'::/'+name,p]);assert p.read_bytes()==expected.read_bytes();r['files'].append(dict(file=name,sha256=sha(p),bytes=p.stat().st_size,exact_match=True))
 raw_before=sha(raw);check=subprocess.run(['fsck.fat','-n',str(raw)],stdout=subprocess.PIPE,stderr=subprocess.STDOUT,text=True);assert check.returncode==0 and sha(raw)==raw_before and sha(iso)==before
 r.update(passed=True,virtual_bytes=n,raw_matches_data_fork=True,fsck_exit=check.returncode,fsck_output=check.stdout,dmg_sha256=sha(dmg),raw_sha256=raw_before,independent_info=info)
finally:output.write_text(json.dumps(r,indent=2)+'\n')
print('PASS current-ISO independent BaseSystem: QEMU DMG decode, exact raw fork, current Recovery kernel/volume, read-only fsck, source invariant',flush=True)
