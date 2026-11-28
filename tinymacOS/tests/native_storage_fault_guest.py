#!/usr/bin/env python3
"""Retail UP timeout with QEMU block throttling, real HID and native driver.
Read-only QMP kernel counters, no guest memory/register/syscall injection.
Not a physical-HBA, USB or Recovery/install acceptance claim.
"""
from pathlib import Path
import hashlib,json,os,re,shlex,struct,subprocess,sys,tempfile,time,traceback
from image8_manager_guest import QA,ROOT

def main():
    iso=Path(sys.argv[1]).resolve();kernel=Path(sys.argv[2]).resolve();fixture=Path(sys.argv[3]).resolve();kind=sys.argv[4]
    assert kind in ('nvme','ahci')
    w=Path(tempfile.mkdtemp(prefix='tmc-native-'+kind+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir()
    symbols={}
    for line in subprocess.check_output(['nm','-n',str(kernel)],text=True).splitlines():
        a=line.split()
        if len(a)==3 and a[2] in ('fs_storage_yields','fs_gate_grants','fs_gate_waits','fs_gate'):symbols[a[2]]=int(a[0],16)
    assert len(symbols)==4
    os.environ.update(TMC_MEM='768',TMC_SMP='1',TMC_POINTER='tablet')
    fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20)
    subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
    subprocess.run(['mcopy','-i',str(fat),str(fixture/'normal.dmg'),'::normal.dmg'],check=True)
    disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
    with disk.open('wb') as out,fat.open('rb') as src:
        out.write(mbr);out.truncate(65<<20);at=1<<20
        while chunk:=src.read(1<<20):
            if any(chunk):out.seek(at);out.write(chunk)
            at+=len(chunk)
    fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest()
    device='nvme,drive=faultbacking,serial=NATIVEFAULT' if kind=='nvme' else 'ide-hd,drive=faultbacking,bus=ide.0'
    launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(ROOT/'tools/run-qemu.sh'))+' -drive '+shlex.quote('if=none,id=faultbacking,format=raw,file='+str(disk))+' -device '+shlex.quote(device)+' "$@"\n');launcher.chmod(0o755)
    result={'status':'running','work':str(w),'kind':kind,'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'kernel_debug_sha256':hashlib.sha256(kernel.read_bytes()).hexdigest(),'scope':__doc__,'symbols':symbols,'checks':[]}
    def record(name,**details):
        result['checks'].append({'name':name,**details});(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS '+name+' '+json.dumps(details),flush=True)
    def read64(g,address):
        raw=g.req('human-monitor-command',**{'command-line':f'xp /1gx 0x{address:x}'})
        values=re.findall(r':\s*(0x[0-9a-fA-F]+)',raw);assert len(values)==1,raw;return int(values[0],16)
    def counters(g):return {name:read64(g,at) for name,at in symbols.items() if name!='fs_gate'}
    def owner(g):return read64(g,symbols['fs_gate'])>>32
    def throttle(g,bps):
        # QEMU host backend only. Guest still submits ordinary AHCI/NVMe DMA.
        g.req('block_set_io_throttle',device='faultbacking',bps=bps,bps_rd=0,bps_wr=0,iops=0,iops_rd=0,iops_wr=0)
    print('WORK '+str(w),flush=True)
    try:
        with QA(iso,w,ev,'fault-'+kind,live=True,launcher=launcher) as g:
            g.enroll(name='FaultQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(.6)
            g.cmd('hdiutil verify /Volumes/disk0s1/normal.dmg','Checksum data fork',timeout=90)
            baseline=counters(g);record('Normal command before fault',counters=baseline)
            g.key('meta_l-k');g.type('hdiutil verify /Volumes/disk0s1/normal.dmg');throttle(g,1)
            start=time.monotonic();g.key('ret',.2)
            deadline=time.monotonic()+10
            while time.monotonic()<deadline and counters(g)['fs_storage_yields']<=baseline['fs_storage_yields']:time.sleep(.1)
            during=counters(g);assert during['fs_storage_yields']>baseline['fs_storage_yields'] and owner(g),during
            t=time.monotonic();g.key('meta_l-spc');g.visible('Ricerca Spotlight',4);elapsed=time.monotonic()-t;assert owner(g)
            g.shot('01-native-dma-wait-input');g.key('esc');record('Input visible during native DMA wait',shortcut_to_pixels_seconds=round(elapsed,3),owner=owner(g),counters=during)
            # No more keyboard commands that would make Terminal wait on FS.
            # The command must return while backend remains throttled.
            g.visible(('File immagine non valido','Sorgente non disponibile','Contenitore non supportato','Verifica fallita'),55)
            elapsed=time.monotonic()-start;assert 25<elapsed<60,elapsed
            final=counters(g);assert final['fs_storage_yields']>during['fs_storage_yields']
            record('Timed-out read returned without host unthrottle',seconds=round(elapsed,3),counters=final);g.shot('02-deadline-error')
            throttle(g,0);time.sleep(2)
            g.key('meta_l-k');g.cmd('echo NATIVE_TIMEOUT_DRAINED','NATIVE_TIMEOUT_DRAINED');g.key('meta_l-k');g.cmd('hdiutil info','Nessuna immagine collegata.')
            record('Backend unthrottled after timeout; no image published and volatile terminal remains usable')
        after=hashlib.sha256(disk.read_bytes()).hexdigest();assert after==before;result.update(status='pass',source_disk_sha256_before_after=after)
    except Exception as error:
        result.update(status='fail',error=repr(error),traceback=traceback.format_exc());raise
    finally:
        (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2),flush=True)
if __name__=='__main__':main()
