#!/usr/bin/env python3
"""Retail live guest: wide paths via keyboard, common syscalls and image source.
QEMU NVMe FAT32 backing is disposable and checked read-only afterwards.
Not USB hardware, Recovery/installed or complete M8 acceptance.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile,time,traceback
from image8_manager_guest import QA,ROOT

def main():
    iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve()
    w=Path(tempfile.mkdtemp(prefix='tmc-wide-guest-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir()
    os.environ.update(TMC_MEM='768',TMC_SMP=os.environ.get('WIDE_SMP','1'),TMC_POINTER='tablet')
    fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20)
    subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
    folder='directory-'+'a'*140;image='image-'+'b'*140+'.dmg';proof='proof-'+'c'*140+'.txt'
    subprocess.run(['mmd','-i',str(fat),'::'+folder],check=True)
    subprocess.run(['mcopy','-i',str(fat),str(fixtures/'normal.dmg'),'::'+folder+'/'+image],check=True)
    text=w/'proof.txt';text.write_text('WIDE_GUEST_CONTENT_OK\n')
    subprocess.run(['mcopy','-i',str(fat),str(text),'::'+folder+'/'+proof],check=True)
    disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
    with disk.open('wb') as out,fat.open('rb') as src:
        out.write(mbr);out.truncate(65<<20);at=1<<20
        while chunk:=src.read(1<<20):
            if any(chunk):out.seek(at);out.write(chunk)
            at+=len(chunk)
    fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest()
    launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=widebacking,format=raw,file='+str(disk))+' -device nvme,drive=widebacking,serial=WIDEABI "$@"\n');launcher.chmod(0o755)
    result={'status':'running','work':str(w),'scope':__doc__,'vcpus':os.environ['TMC_SMP'],'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'checks':[],'longest_command':0}
    def save():(w/'result.json').write_text(json.dumps(result,indent=2)+'\n')
    def command(g,line,expected):
        g.key('meta_l-k');g.cmd(line,expected,timeout=90)
        result['checks'].append({'command':line,'enter_to_expected_pixels_seconds':round(g.last_command_seconds,3)})
        result['longest_command']=max(len(line),result['longest_command']);save();print('PASS '+line,flush=True)
    print('WORK '+str(w),flush=True);save()
    try:
        with QA(iso,w,ev,'wide',live=True,launcher=launcher) as g:
            g.enroll(name='WideQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(.6)
            base='/Volumes/disk0s1/'+folder
            command(g,'cat '+base+'/'+proof,'WIDE_GUEST_CONTENT_OK')
            command(g,'hdiutil verify '+base+'/'+image,'Checksum data fork')
            command(g,'hdiutil attach '+base+'/'+image,'Immagine collegata in sola lettura.')
            command(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
            command(g,'umount disk0s1','Volume usato come sorgente')
            g.shot('01-long-path-backed-image')
            command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil info','Nessuna immagine collegata.')
            command(g,'echo WIDE_ABI_GUEST_OK','WIDE_ABI_GUEST_OK');g.shot('02-wide-terminal-usable')
        after=hashlib.sha256(disk.read_bytes()).hexdigest();assert before==after
        result.update(status='pass',backing_before_sha256=before,backing_after_sha256=after);save()
    except Exception:
        result.update(status='fail',error=traceback.format_exc());save();raise
if __name__=='__main__':main()
