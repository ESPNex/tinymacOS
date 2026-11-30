#!/usr/bin/env python3
"""Real live+second cold live boot: xHCI/EHCI x FAT32/NTFS/exFAT/TMCFS2 x512/4096.
Disposable host-authored GPT media. NOT GUI installation/internal Recovery or
physical hardware. Foreign FAT/NTFS extracted with independent tools; exFAT/native
content uses project RO readers plus external exFAT fsck/native verifier.
Usage: usb_filesystem_matrix_guest.py ISO EXTERNAL_OUTPUT [CONTROLLER FS LBA]
"""
from pathlib import Path
import os,sys,json,hashlib,subprocess,struct,tempfile,shlex,time,zlib,uuid
from image8_manager_guest import QA as ManagerQA,ROOT
from boot_recovery import RecoveryKey
class QA(RecoveryKey,ManagerQA):recovery_text='Ripristina da una copia locale'
NATIVE=r'''
#define main original_fixture_main
#include "volume_export_fixture.c"
#undef main
int main(int argc,char**argv){assert(argc==4);int seed=!strcmp(argv[1],"seed");fd=open(argv[2],seed?O_RDWR:O_RDONLY);assert(fd>=0);u64 bytes=strtoull(argv[3],0,0);Tmc2 fs;T2Io io={0,bytes/T2_BLOCK,rd,seed?wr:deny_write,fl,al,fr};u8 p[65537];for(unsigned i=0;i<sizeof p;i++)p[i]=(i*17+23)&255;
 if(seed){assert(!tmc2_format(&fs,io));u64 file=node(&fs,1,"proof.bin",T2_FILE);assert(tmc2_write(&fs,file,0,p,sizeof p)==sizeof p);assert(!tmc2_collect(&fs));}else{assert(!tmc2_mount(&fs,io));T2Entry e;assert(!tmc2_lookup(&fs,1,"copy.bin",&e)&&e.size==sizeof p);u8 out[8192];for(u64 at=0;at<sizeof p;){unsigned n=MIN(sizeof out,sizeof p-at);assert(tmc2_read(&fs,e.key,at,out,n)==n&&!memcmp(out,p+at,n));at+=n;}}assert(!tmc2_verify(&fs));tmc2_close(&fs);close(fd);return 0;}
'''
FOREIGN=r'''
#define main original_foreign_main
#include "foreignfs_host.c"
#undef main
int main(int argc,char**argv){assert(argc==2);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));ForeignFs*f=calloc(1,sizeof *f);assert(f&&!fv_mount_alloc(f,&input,st.st_size,readfile,al,fr));FvNode root,n;assert(!fv_root(f,&root)&&!fv_lookup(f,&root,"copy.bin",&n));readproof(f,&n,65537,0);fv_release(f);free(f);assert(!writes);close(input);return 0;}
'''
def digest(p):
 with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def guards(p):
 with p.open('rb') as f:
  head=f.read(1<<20);f.seek(-(1<<20),2);return hashlib.sha256(head+f.read(1<<20)).hexdigest()
def run(*args):return subprocess.run(list(map(str,args)),check=True,stdout=subprocess.PIPE,stderr=subprocess.STDOUT).stdout

def gpt(disk,volume,lba,tag):
 size=volume.stat().st_size;assert size%lba==0;total=(size+(2<<20))//lba;start=(1<<20)//lba;eb=(16384+lba-1)//lba;entries=bytearray(16384);entries[:16]=uuid.UUID('ebd0a0a2-b9e5-4433-87c0-68b6b72699c7').bytes_le;entries[16:32]=uuid.uuid5(uuid.NAMESPACE_URL,tag+'-part').bytes_le;struct.pack_into('<QQQ',entries,32,start,start+size//lba-1,0);entries[56:56+len('M8 MATRIX'.encode('utf-16le'))]='M8 MATRIX'.encode('utf-16le');ec=zlib.crc32(entries)
 def header(at,other,table):
  h=bytearray(lba);struct.pack_into('<8sIIIIQQQQ16sQIII',h,0,b'EFI PART',0x10000,92,0,0,at,other,2+eb,total-eb-2,uuid.uuid5(uuid.NAMESPACE_URL,tag).bytes_le,table,128,128,ec);struct.pack_into('<I',h,16,zlib.crc32(h[:92]));return h
 m=bytearray(lba);m[450]=0xee;struct.pack_into('<II',m,454,1,min(total-1,0xffffffff));m[510:512]=b'\x55\xaa'
 with disk.open('wb') as f,volume.open('rb') as v:
  f.truncate(total*lba);f.write(m);f.seek(lba);f.write(header(1,total-1,2));f.seek(2*lba);f.write(entries);at=1<<20
  while chunk:=v.read(1<<20):
   if any(chunk):f.seek(at);f.write(chunk)
   at+=len(chunk)
  f.seek((total-1-eb)*lba);f.write(entries);f.seek((total-1)*lba);f.write(header(total-1,1,total-1-eb))
 return size

def main():
 iso=Path(sys.argv[1]).resolve();out=Path(sys.argv[2]).resolve();assert out.is_relative_to('/var/tmp');out.mkdir(parents=True,exist_ok=True);build=out/'helpers';build.mkdir(exist_ok=True)
 common=['gcc','-O2','-fno-builtin','-I'+str(ROOT/'include'),'-I'+str(ROOT/'tests')]
 for name,code,units in [('native',NATIVE,['storage/tmcbfs2.c','crypto/sha256.c','kernel/string.c']),('foreign',FOREIGN,['storage/foreignfs.c','storage/exfat_copy.c','kernel/string.c'])]:
  (build/(name+'.c')).write_text(code);run(*common,build/(name+'.c'),*[ROOT/x for x in units],'-o',build/name)
 run(*common,ROOT/'tests/foreignfs_host.c',ROOT/'storage/foreignfs.c',ROOT/'storage/exfat_copy.c',ROOT/'kernel/string.c','-o',build/'exfat-generator')
 payload=bytes((i*17+23)&255 for i in range(65537));proof=out/'proof.bin';proof.write_bytes(payload);expected=hashlib.sha256(payload).hexdigest();rows=[]
 cases=[(c,f,int(n)) for c in ['xhci','ehci'] for f in ['fat32','ntfs','exfat','tmcfs2'] for n in [512,4096]] if len(sys.argv)==3 else [(sys.argv[3],sys.argv[4],int(sys.argv[5]))]
 for controller,fs,lba in cases:
  assert controller in ['xhci','ehci'] and fs in ['fat32','ntfs','exfat','tmcfs2'] and lba in [512,4096]
  name=f'{controller}-{fs}-{lba}';w=Path(tempfile.mkdtemp(prefix='tmc-usb-matrix-'+name+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir();vol=w/'volume.img';disk=w/'external.raw';r=dict(case=name,passed=False,work=str(w),controller=controller,device_logical_bytes=lba,mode='live then second cold live boot',partition_scheme='GPT with both headers/entry arrays and valid CRCs; not MBR-on-4Kn',iso_sha256=digest(iso),host_formatted_fixture=True,physical_hardware=False,checks=[]);start=time.monotonic();print('WORK',str(w),flush=True)
  try:
   if fs=='exfat':run(build/'exfat-generator','export',vol)
   else:
    vol.touch();os.truncate(vol,(320 if fs in ['fat32','ntfs'] else 32)<<20)
    if fs=='fat32':run('mkfs.fat','--invariant','-F32','-s1','-S',lba,vol);run('mcopy','-i',vol,proof,'::proof.bin')
    elif fs=='ntfs':run('mkntfs','-F','-Q','-s',lba,vol);run('ntfscp',vol,proof,'/proof.bin')
    else:run(build/'native','seed',vol,vol.stat().st_size)
   size=gpt(disk,vol,lba,name);r['filesystem_sector_bytes']=lba if fs in ['fat32','ntfs'] else (512 if fs=='exfat' else 16384);r['backing_sha256_before']=digest(disk);r['outside_partition_sha256_before']=guards(disk);vol.unlink()
   launcher=w/'launch.sh';base=ROOT/'tools'/('run-qemu.sh' if controller=='xhci' else 'run-input-qa.sh');device=f'usb-storage,id=usbmatrix,drive=matrix,bus={controller}.0,port=3,serial=M8MATRIX,logical_block_size={lba},physical_block_size={lba}'
   launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(base))+' -drive '+shlex.quote('if=none,id=matrix,format=raw,file='+str(disk))+' -device '+shlex.quote(device)+' "$@"\n');launcher.chmod(0o755)
   os.environ.update(TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet' if controller=='xhci' else 'mouse',TMC_TEST_INPUT='ehci-kbd',TMC_TEST_FIRMWARE='uefi')
   for cold in [False,True]:
    with QA(iso,w,ev,'usb-matrix-cold' if cold else 'usb-matrix',live=True,launcher=launcher) as g:
     x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8);g.visible('Sessione locale');assert g.req('qom-get',path='/machine/peripheral/usbmatrix',property='logical_block_size')==lba
     def cmd(s,want=None):
      g.key('meta_l-k');g.cmd(s,want,timeout=180);r['checks'].append(dict(command=s,expected=want,cold_boot=cold,seconds=round(g.last_command_seconds,3)));print('PASS',name,'cold' if cold else 'initial',s,flush=True)
     cmd('echo USB_MATRIX_INPUT_OK','USB_MATRIX_INPUT_OK')
     if not cold:
      cmd('shasum -a 256 /Volumes/disk0s1/proof.bin',expected);cmd('cp /Volumes/disk0s1/proof.bin /Volumes/disk0s1/copy.bin');cmd('shasum -a 256 /Volumes/disk0s1/copy.bin',expected);cmd('umount disk0s1','Volume smontato.');cmd('mount disk0s1','Volume montato.')
     cmd('shasum -a 256 /Volumes/disk0s1/copy.bin',expected);cmd('umount disk0s1','Volume smontato.');cmd('off');g.p.wait(timeout=25)
   with disk.open('rb') as f,vol.open('wb') as v:
    f.seek(1<<20);left=size
    while left:chunk=f.read(min(left,1<<20));assert chunk;v.write(chunk);left-=len(chunk)
   if fs=='fat32':assert run('mtype','-i',vol,'::copy.bin')==payload;r['filesystem_check']=run('fsck.fat','-n',vol).decode()
   elif fs=='ntfs':assert run('ntfscat',vol,'/copy.bin')==payload;r['filesystem_check']=run('ntfsfix','-n',vol).decode();r['checker_limit']='ntfsfix -n is not Windows chkdsk or full NTFS fsck'
   elif fs=='exfat':run(build/'foreign',vol);r['filesystem_check']=run('fsck.exfat','-n',vol).decode();r['content_oracle']='Project RO ForeignFs; structural fsck is independent exfatprogs'
   else:run(build/'native','verify',vol,size);r['filesystem_check']='Project native RO mount, full verification and exact bytes; not independent implementation'
   r['outside_partition_sha256_after']=guards(disk);assert r['outside_partition_sha256_after']==r['outside_partition_sha256_before'];r.update(passed=True,backing_sha256_after=digest(disk),copy_sha256=expected)
  except Exception as error:r['failure']=repr(error);print('FAIL',name,repr(error),flush=True)
  finally:
   r['seconds']=round(time.monotonic()-start,3);(w/'result.json').write_text(json.dumps(r,indent=2)+'\n');rows.append(r);(out/'result.json').write_text(json.dumps(dict(passed=all(x['passed'] for x in rows) and len(rows)==len(cases),scope=__doc__,cases=rows),indent=2)+'\n')
 raise SystemExit(int(any(not r['passed'] for r in rows)))
if __name__=='__main__':main()
