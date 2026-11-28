#!/usr/bin/env python3
"""M8.1 live retail integration via real keyboard and actual external FAT backing.
No instrumentation, service injection or writes to a user disk. Not the full
Recovery/installed/USB/4Kn/performance matrix. Requires generated M8.1 fixtures.
"""
from pathlib import Path
import hashlib,json,os,shlex,struct,subprocess,sys,tempfile,time
sys.path.insert(0,'/home/user/tinymacOS/tests')
from retail_guest import Retail
from guest import KEYS
ROOT=Path('/home/user/tinymacOS')
class QA(Retail):
    def type(self,text):
        for c in text:self.key(KEYS.get(c,('shift-'+c.lower() if c.isupper() else c)),dt=.10,hold=.07)
    def cmd(self,s,expect=None,timeout=24):
        self.visible('Sessione locale',max(timeout,180),faces=(0,))
        self.type(s)
        start=time.monotonic();self.key('ret',.2)
        answer=self.visible(expect,timeout) if expect else None
        self.last_command_seconds=time.monotonic()-start
        return answer
    def firmware_picker(self):
        pass # Do not send picker input or depend on optional host OCR.
    def ocr(self,*args,**kwargs):
        return 'Optional host OCR not used; inspect the captured failure screenshot.'
def main():
    iso=Path(sys.argv[1]).resolve();fixtures=Path(sys.argv[2]).resolve();apple_only='--apple-only' in sys.argv[3:]
    bulk='--bulk' in sys.argv[3:];nested='--nested' in sys.argv[3:];containers='--containers' in sys.argv[3:]
    w=Path(tempfile.mkdtemp(prefix='tmc-m81-guest-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir()
    os.environ.update(TMC_MEM='768',TMC_SMP='2',TMC_POINTER='tablet')
    fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20)
    subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
    names=['test.iso','normal.dmg','corrupt.dmg']
    if apple_only or bulk:names+=['hfsplus.img','apfs.img','hfs-directory-links.img','apfs-checkpoint-tree.img','hfs-zbm13.img','hfs-zbm14.img','apfs-zbm13.img','apfs-zbm14.img']
    if bulk:names+=['bulk/'+codec+'.dmg' for codec in ('adc','zlib','bzip','xz','lzfse')]
    if nested:names+=['bulk/nested.dmg']
    if containers:names += ['set-first.dmg','set-first.002.dmgpart','set-first.003.dmgpart','set-last.dmg','set-last.002.dmgpart','set-last.003.dmgpart','legacy.001.dmg','legacy.002.dmg','legacy.003.dmg','ndif-raw.bin','ndif-adc.bin','set-resource.dmg','set-resource.002.dmgpart','set-resource.003.dmgpart','set-binary.dmg','set-binary.002.dmgpart','set-binary.003.dmgpart','ndif-raw-single1.bin','ndif-raw-single2.bin','ndif-adc-single1.bin','ndif-adc-single2.bin']
    for name in names:
        subprocess.run(['mcopy','-i',str(fat),str(fixtures/name),'::'+Path(name).name],check=True)
    disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
    with disk.open('wb') as out,fat.open('rb') as src:
        out.write(mbr);out.truncate(65<<20);at=1<<20
        while chunk:=src.read(1<<20):
            if any(chunk):out.seek(at);out.write(chunk)
            at+=len(chunk)
    fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest()
    launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=imagebacking,format=raw,file='+str(disk))+' -device nvme,drive=imagebacking,serial=M81IMAGE "$@"\n');launcher.chmod(0o755)
    result={'status':'running','work':str(w),'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'scope':('M8.2 authored HFS+/APFS volumes live on NVMe FAT32 backing' if apple_only else 'M8.1 live on NVMe FAT32 backing')+'; not complete M8 acceptance','checks':[]}
    result['timings']=[];result['timing_scope']='Host monotonic Enter-to-expected-pixels, includes QMP/screenshot/pixel search overhead; excludes typing. Single QEMU sample, not IRQ-off duration or input latency.'
    if bulk:result['scope']='M8.3b.1 live common+Apple core+4MiB file in ADC/zlib/bzip2/XZ/LZFSE UDIF; not full M8 acceptance'
    if nested:result['scope']+='; M8.3b.2 nested compressed source, parent pin and corrupt-child rollback'
    (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('WORK '+str(w),flush=True)
    def command(g,line,expected):
        g.key('meta_l-k')
        try:g.cmd(line,expected,timeout=180)
        except Exception:
            debug=[]
            for cpu in range(2):
                try:
                    debug.append(g.req('human-monitor-command',**{'command-line':'info registers','cpu-index':cpu}))
                except Exception as error:debug.append(repr(error))
            (w/'registers.txt').write_text('\n'.join(debug));result.update(status='fail',failed_command=line)
            (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('DIAGNOSTICS '+str(w/'registers.txt'),flush=True);raise
        time.sleep(.2);result['checks'].append(line);result['timings'].append({'command':line,'enter_to_expected_pixels_seconds':round(g.last_command_seconds,3)})
        (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS '+line+' seconds='+str(result['timings'][-1]['enter_to_expected_pixels_seconds']),flush=True)
    with QA(iso,w,ev,'m81',live=True,launcher=launcher) as g:
        g.enroll(name='ImageQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(.6)
        command(g,'echo M81_READY','M81_READY')
        if not apple_only:
            command(g,'hdiutil attach /Volumes/disk0s1/test.iso','Immagine collegata in sola lettura.')
            command(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
            command(g,'umount disk0s1','Volume usato come sorgente')
            command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil verify /Volumes/disk0s1/normal.dmg','Checksum data fork')
            command(g,'hdiutil attach /Volumes/disk0s1/normal.dmg','Immagine collegata in sola lettura.')
            command(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
            command(g,'hdiutil verify disk1','Checksum data fork');g.shot('01-dmg-verify')
            command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil attach /Volumes/disk0s1/corrupt.dmg','Checksum DMG non valido')
            command(g,'hdiutil info','Nessuna immagine collegata.');g.shot('02-corruption-no-publication')
        if apple_only or bulk:
            for image,path in [('hfsplus.img','/Volumes/disk1s1/hello.txt'),('apfs.img','"/Volumes/disk1s1/Test APFS/hello.txt"')]:
                command(g,'hdiutil attach /Volumes/disk0s1/'+image,'Immagine collegata in sola lettura.')
                command(g,'cat '+path,'APPLE_VOLUME_PROOF')
                command(g,'hdiutil detach disk1','Immagine scollegata.')
            for image,path in [('hfs-directory-links.img','/TimeMachine/inside.txt'),('apfs-checkpoint-tree.img','/Volume 2/Documenti/inside.txt'),('hfs-zbm13.img','/compressed'),('hfs-zbm14.img','/compressed'),('apfs-zbm13.img','/Test APFS/compressed'),('apfs-zbm14.img','/Test APFS/compressed')]:
                command(g,'hdiutil attach /Volumes/disk0s1/'+image,'Immagine collegata in sola lettura.')
                command(g,'shasum -a 256 "/Volumes/disk1s1'+path+'"','f9173426b22d19b8c1f1a7c137202ff2a6af32ea3b86380aa411362d3209d136')
                command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil info','Nessuna immagine collegata.');g.shot('03-apple-core-paths')
        if bulk:
            expected=(fixtures/'bulk/bulk.sha256').read_text().strip()
            for codec in ('adc','zlib','bzip','xz','lzfse'):
                command(g,'hdiutil attach /Volumes/disk0s1/'+codec+'.dmg','Immagine collegata in sola lettura.')
                command(g,'shasum -a 256 /Volumes/disk1s1/bulk.bin',expected)
                g.shot('04-bulk-'+codec)
                command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil info','Nessuna immagine collegata.')
        if containers:
            for name in ('set-first.dmg','set-last.dmg','legacy.001.dmg','ndif-raw.bin','ndif-adc.bin','set-resource.dmg','set-binary.dmg','ndif-raw-single1.bin','ndif-raw-single2.bin','ndif-adc-single1.bin','ndif-adc-single2.bin'):
                command(g,'hdiutil attach /Volumes/disk0s1/'+name,'Immagine collegata in sola lettura.')
                command(g,'cat /Volumes/disk1s1/proof.txt','IMAGE8_ISO_CONTENT')
                command(g,'hdiutil verify disk1','Checksum assente' if name.endswith('.bin') else 'Checksum data fork')
                command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil info','Nessuna immagine collegata.');g.shot('06-segments-ndif')
        if nested:
            expected=(fixtures/'bulk/bulk.sha256').read_text().strip()
            command(g,'hdiutil attach /Volumes/disk0s1/nested.dmg','Immagine collegata in sola lettura.')
            command(g,'hdiutil attach /Volumes/disk1s1/bad.dmg','Checksum DMG non valido')
            command(g,'hdiutil attach /Volumes/disk1s1/inner.dmg','Immagine collegata in sola lettura.')
            command(g,'hdiutil detach disk1','Immagine in uso')
            command(g,'umount disk1s1','Volume usato come sorgente')
            command(g,'shasum -a 256 /Volumes/disk2s1/bulk.bin',expected)
            command(g,'hdiutil verify disk2','Checksum data fork')
            g.shot('05-nested-lzfse-zlib')
            command(g,'hdiutil detach disk2','Immagine scollegata.')
            command(g,'hdiutil detach disk1','Immagine scollegata.')
            command(g,'hdiutil info','Nessuna immagine collegata.')

    after=hashlib.sha256(disk.read_bytes()).hexdigest();assert after==before,(before,after)
    result.update(status='pass',source_disk_sha256_before_after=after)
    (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2),flush=True)
if __name__=='__main__':main()
