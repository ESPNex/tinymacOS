#!/usr/bin/env python3
"""Real native hdiutil Image4 Apple anchor/role/policy/caos/casy/full seal audit.
All input via unchanged retail USB keyboard, success read from fresh pixels.
No injected services, guest-memory inspection, generated screenshots or writes
on the Apple corpus. Not device secure boot, hardware or full61 acceptance.
Usage: image4_guest.py ISO EXTERNAL_CORPUS OUTPUT [--optical-recovery|--installed FIXTURE_JSON|--recovery FIXTURE_JSON]
"""
from pathlib import Path
import os,sys,struct,subprocess,hashlib,tempfile,shlex,json,time
from image8_manager_guest import QA,ROOT
from boot_recovery import RecoveryKey

def digest(p):
    with Path(p).open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
    iso,corpus,output=map(lambda s:Path(s).resolve(),sys.argv[1:4]);assert output.is_relative_to('/var/tmp');output.parent.mkdir(parents=True,exist_ok=True)
    mode=sys.argv[4][2:] if len(sys.argv)>4 else 'live';assert mode in ['live','optical-recovery','installed','recovery'];recovery=mode in ['recovery','optical-recovery'];fixture=json.loads(Path(sys.argv[5]).read_text()) if mode in ['installed','recovery'] else None
    if fixture:assert fixture['passed'] and fixture['iso_sha256']==digest(iso)
    names={'image.img':('096-63034-082.dmg','d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe'),'ticket.im4m':('ticket.im4m','5d664050cd6b5d4e2452f5ca73f8dee44e299e5386ce839b7f5d5973bc75d778'),'seal.im4p':('096-63034-082.dmg.root_hash','80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343')}
    work=Path(tempfile.mkdtemp(prefix='tmc-image4-'+mode+'-',dir='/var/tmp'));ev=work/'evidence';ev.mkdir();fat=work/'fat.img';fat.touch();os.truncate(fat,64<<20)
    subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
    for target,(source,pin) in names.items():
        assert digest(corpus/source)==pin
        subprocess.run(['mcopy','-i',str(fat),str(corpus/source),'::'+target],check=True)
    for target,source,at in [('bad.im4m','ticket.im4m',900),('bad.im4p','096-63034-082.dmg.root_hash',40)]:
        data=bytearray((corpus/source).read_bytes());data[at]^=1;path=work/target;path.write_bytes(data);subprocess.run(['mcopy','-i',str(fat),str(path),'::'+target],check=True)
    disk=work/'external.raw';mbr=bytearray(512);mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512);mbr[510:]=b'\x55\xaa'
    with disk.open('wb') as out,fat.open('rb') as source:
        out.write(mbr);out.truncate(65<<20);out.seek(1<<20)
        while data:=source.read(1<<20):out.write(data)
    fat.unlink();before=digest(disk)
    launcher=work/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=image4backing,format=raw,file='+str(disk))+' -device nvme,drive=image4backing,serial=IMAGE4CORPUS "$@"\n');launcher.chmod(0o755)
    os.environ.update(TMC_MEM='768',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
    class Recovery(RecoveryKey,QA):recovery_text='Ripristina da una copia locale'
    class Installed(QA):initial='Fs2Install'
    result=dict(passed=False,mode=mode,iso_sha256=digest(iso),work=str(work),policy='j180dap-22G74 offline content authentication, not device identity/secure boot/antirollback',root_sha256='90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7',scope=__doc__,backing_sha256_before=before,corpus_sha256={k:v[1] for k,v in names.items()},checks=[],physical_hardware=False)
    def save():output.write_text(json.dumps(result,indent=2)+'\n')
    save();print('WORK',work,flush=True)
    try:
        with (Recovery if recovery else Installed if fixture else QA)(('/not-attached' if fixture else iso),(Path(fixture['work']) if fixture else work),ev,'image4',launcher=launcher,**(dict(disk='target',boot_disk=True) if fixture else dict(live=True))) as g:
            if fixture:assert str(iso) not in str(g.req('query-block'))
            if mode=='live':g.enroll('Image4QA')
            elif mode=='installed':g.unlock()
            if recovery:
                x,y=g.visible('Utility',box=(0,0,800,34));g.click(x+12,y+8);x,y=g.visible('Terminale',box=(0,34,900,300));g.click(x+20,y+8)
            else:g.key('meta_l-spc');g.type('Terminale');g.key('ret')
            g.visible('Sessione locale')
            backing='/Volumes/disk1s1/' if fixture else '/Volumes/disk0s1/'
            def command(line,want,timeout=180):
                g.visible('Sessione locale',180,faces=(0,));g.key('meta_l-k');g.cmd(line,want,timeout=timeout)
                row=dict(command=line,expected=want,seconds=round(g.last_command_seconds,6));result['checks'].append(row);save();print('PASS',row,flush=True)
            prefix='hdiutil apple4-verify j180dap-22G74 '+backing+'image.img '
            command(prefix+backing+'bad.im4m '+backing+'seal.im4p','Image4 non verificato:')
            command(prefix+backing+'ticket.im4m '+backing+'bad.im4p','Image4 non verificato:')
            command('hdiutil info','Nessuna immagine collegata.')
            command(prefix+backing+'ticket.im4m '+backing+'seal.im4p','Image4 Apple verificato:',timeout=900)
            # Require counters from that same fresh terminal result, not only
            # an early/provisional message or unrelated checksum output.
            g.visible('2001; byte logici verificati: 21069824',30)
            command('hdiutil info','Nessuna immagine collegata.')
            command('umount '+('disk1s1' if fixture else 'disk0s1'),'Volume smontato.')
            command('mount '+('disk1s1' if fixture else 'disk0s1'),'Volume montato.')
            command('shasum -a 256 '+backing+'ticket.im4m',names['ticket.im4m'][1])
            command('off',None);g.p.wait(timeout=25)
        result['backing_sha256_after']=digest(disk);assert result['backing_sha256_after']==before;result['passed']=True
    except Exception as e:result['failure']=repr(e);raise
    finally:save()
if __name__=='__main__':main()
