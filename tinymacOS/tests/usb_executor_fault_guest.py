#!/usr/bin/env python3
"""Retail USB worker timeout with an externally delayed NBD backend and real HID.
Read-only QMP kernel counters, no guest memory/register/syscall injection.
Not physical USB hardware or Recovery/install acceptance.
"""
from pathlib import Path
import hashlib,json,os,re,shlex,struct,subprocess,sys,tempfile,time,traceback
from image8_manager_guest import QA,ROOT
from usb_delayed_nbd import DelayedNBD

def main():
    iso=Path(sys.argv[1]).resolve();kernel=Path(sys.argv[2]).resolve();fixture=Path(sys.argv[3]).resolve();kind=sys.argv[4]
    assert kind in ('xhci','ehci')
    cancel='--cancel-unplug' in sys.argv[5:]
    w=Path(tempfile.mkdtemp(prefix='tmc-usb-worker-'+kind+'-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir()
    symbols={}
    for line in subprocess.check_output(['nm','-n',str(kernel)],text=True).splitlines():
        a=line.split()
        if len(a)==3 and a[2] in ('fs_storage_yields','fs_gate_grants','fs_gate_waits','fs_gate','usb_executor_submitted','usb_executor_completed','usb_executor_active','usb_executor_errors','usb_executor_irqoff_rejected','usb_executor_max_ns','fs_gate_kill_deferrals','snapshot_generation'):symbols[a[2]]=int(a[0],16)
    assert len(symbols)==12
    os.environ.update(TMC_MEM='768',TMC_SMP='1',TMC_POINTER='tablet' if kind=='xhci' else 'mouse',TMC_TEST_INPUT='ehci-kbd',TMC_TEST_FIRMWARE='uefi')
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
    backend=DelayedNBD(disk,seconds=6)
    device='usb-storage,id=usbworkerfault,drive=faultbacking,bus='+kind+'.0,port=3,serial=USBWORKERFAULT'
    base=ROOT/'tools'/('run-qemu.sh' if kind=='xhci' else 'run-input-qa.sh')
    launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(base))+' -drive '+shlex.quote('if=none,id=faultbacking,format=raw,file=nbd:127.0.0.1:'+str(backend.port))+' -device '+shlex.quote(device)+' "$@"\n');launcher.chmod(0o755)
    result={'status':'running','work':str(w),'kind':kind,'cancel_unplug':cancel,'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'kernel_debug_sha256':hashlib.sha256(kernel.read_bytes()).hexdigest(),'scope':__doc__,'symbols':symbols,'checks':[]}
    def record(name,**details):
        result['checks'].append({'name':name,**details});(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS '+name+' '+json.dumps(details),flush=True)
    def read64(g,address):
        raw=g.req('human-monitor-command',**{'command-line':f'xp /1gx 0x{address:x}'})
        values=re.findall(r':\s*(0x[0-9a-fA-F]+)',raw);assert len(values)==1,raw;return int(values[0],16)
    def counters(g):return {name:read64(g,at)&(0xffffffff if name=='snapshot_generation' else 0xffffffffffffffff) for name,at in symbols.items() if name!='fs_gate'}
    def owner(g):return read64(g,symbols['fs_gate'])>>32
    print('WORK '+str(w),flush=True)
    try:
        with QA(iso,w,ev,'fault-'+kind,live=True,launcher=launcher) as g:
            g.s.settimeout(20);g.enroll(name='FaultQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(.6)
            g.cmd('hdiutil verify /Volumes/disk0s1/normal.dmg','Checksum data fork',timeout=90)
            baseline=counters(g);record('Normal command before fault',counters=baseline)
            g.key('meta_l-k');g.type('hdiutil verify /Volumes/disk0s1/normal.dmg');backend.trigger.set()
            start=time.monotonic();g.key('ret',.2)
            deadline=time.monotonic()+10
            while time.monotonic()<deadline and counters(g)['fs_storage_yields']<=baseline['fs_storage_yields']:time.sleep(.1)
            assert backend.delayed.is_set()
            during=counters(g);assert during['fs_storage_yields']>baseline['fs_storage_yields'] and owner(g),during
            t=time.monotonic();g.key('meta_l-spc');g.visible('Ricerca Spotlight',4);elapsed=time.monotonic()-t;assert owner(g)
            g.shot('01-usb-bot-wait-input');g.key('esc');record('USB HID input visible during BOT worker wait',shortcut_to_pixels_seconds=round(elapsed,3),owner=owner(g),counters=during)
            if cancel:
                # Real input kills the command while its USB request owns the
                # mailbox; real virtual-device removal then exercises teardown.
                g.key('ctrl-c')
                killed=counters(g);assert killed['fs_gate_kill_deferrals']>baseline['fs_gate_kill_deferrals'],killed
                g.req('device_del',id='usbworkerfault')
                g.visible('Sessione locale',45,faces=(0,))
                limit=time.monotonic()+30
                while time.monotonic()<limit:
                    drained=counters(g)
                    if drained['usb_executor_submitted']==drained['usb_executor_completed'] and not owner(g) and drained['snapshot_generation']>baseline['snapshot_generation']:break
                    time.sleep(.1)
                else:raise AssertionError(('killed/unplugged request not drained',drained))
                record('Ctrl-C while USB request pinned plus actual storage unplug; continuation drained and generation advanced',counters=drained)
            else:
                g.visible(('File immagine non valido','Sorgente non disponibile','Contenitore non supportato','Verifica fallita'),45)
            elapsed=time.monotonic()-start;assert 2<elapsed<50,elapsed
            final=counters(g);assert final['fs_storage_yields']>during['fs_storage_yields']
            assert final['usb_executor_errors']>baseline['usb_executor_errors'] and not final['usb_executor_irqoff_rejected']
            assert final['usb_executor_submitted']==final['usb_executor_completed']
            record('Killed/unplugged read drained' if cancel else 'BOT read timeout drained after externally delayed response',seconds=round(elapsed,3),counters=final);g.shot('02-deadline-error')
            assert not backend.errors and backend.writes==0,(backend.errors,backend.writes)
            result['backend']={'delay_seconds':backend.seconds,'reads':backend.reads,'writes':backend.writes,'errors':backend.errors}
            time.sleep(2)
            g.key('meta_l-k');g.cmd('echo USB_TIMEOUT_DRAINED','USB_TIMEOUT_DRAINED');g.key('meta_l-k');g.cmd('hdiutil info','Nessuna immagine collegata.')
            record('No image published, no backend writes and terminal usable after cancellation drain')
        after=hashlib.sha256(disk.read_bytes()).hexdigest();assert after==before;result.update(status='pass',source_disk_sha256_before_after=after)
    except Exception as error:
        result.update(status='fail',error=repr(error),traceback=traceback.format_exc());raise
    finally:
        backend.close()
        (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2),flush=True)
if __name__=='__main__':main()
