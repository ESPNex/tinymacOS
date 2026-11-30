#!/usr/bin/env python3
"""Retail UP proof: actual keyboard/UI, >128MiB LZFSE, contention and kill.
QMP observes diagnostic kernel counters via physical memory; never writes
memory/registers or injects guest syscalls/services. Not physical USB latency.
"""
from pathlib import Path
import hashlib,json,os,re,shlex,struct,subprocess,sys,tempfile,time,traceback
from image8_manager_guest import QA,ROOT

def main():
    iso=Path(sys.argv[1]).resolve();kernel=Path(sys.argv[2]).resolve();fixture=Path(sys.argv[3]).resolve()
    usb=sys.argv[4] if len(sys.argv)>4 else None;assert usb in (None,'xhci','ehci')
    w=Path(tempfile.mkdtemp(prefix='tmc-fsgate-guest-',dir='/var/tmp'));ev=w/'evidence';ev.mkdir()
    symbols={}
    for line in subprocess.check_output(['nm','-n',str(kernel)],text=True).splitlines():
        words=line.split()
        if len(words)==3 and words[2] in ('fs_gate_grants','fs_gate_waits','fs_gate_switches','fs_gate_kill_deferrals','fs_gate','usb_executor_submitted','usb_executor_completed','usb_executor_irqoff_rejected'):symbols[words[2]]=int(words[0],16)
    assert len(symbols)==8
    meta=json.loads((fixture/'fixture.json').read_text());assert hashlib.sha256((fixture/'long.dmg').read_bytes()).hexdigest()==meta['udif_sha256']
    smp=int(os.environ.get('TMC_GATE_SMP','1'));assert smp in (1,2)
    os.environ.update(TMC_MEM='768',TMC_SMP=str(smp),TMC_POINTER='mouse' if usb=='ehci' else 'tablet',TMC_TEST_INPUT='ehci-kbd',TMC_TEST_FIRMWARE='uefi')
    fat=w/'fat.img';fat.touch();os.truncate(fat,64<<20)
    subprocess.run(['mkfs.fat','-F32',str(fat)],check=True,stdout=subprocess.DEVNULL)
    subprocess.run(['mcopy','-i',str(fat),str(fixture/'long.dmg'),'::long.dmg'],check=True)
    disk=w/'external.raw';mbr=bytearray(512);mbr[510:]=b'\x55\xaa';mbr[450]=12;struct.pack_into('<II',mbr,454,2048,(64<<20)//512)
    with disk.open('wb') as out,fat.open('rb') as src:
        out.write(mbr);out.truncate(65<<20);at=1<<20
        while chunk:=src.read(1<<20):
            if any(chunk):out.seek(at);out.write(chunk)
            at+=len(chunk)
    fat.unlink();before=hashlib.sha256(disk.read_bytes()).hexdigest()
    base=ROOT/'tools'/('run-input-qa.sh' if usb=='ehci' else 'run-qemu.sh')
    device=('usb-storage,drive=imagebacking,bus='+usb+'.0,port=3,serial=USBGATE') if usb else 'nvme,drive=imagebacking,serial=FSGATE'
    launcher=w/'launch.sh';launcher.write_text('#!/bin/bash\nexec bash '+shlex.quote(str(base))+' -drive '+shlex.quote('if=none,id=imagebacking,format=raw,file='+str(disk))+' -device '+shlex.quote(device)+' "$@"\n');launcher.chmod(0o755)
    result={'smp':smp,'transport':usb or 'nvme','status':'running','work':str(w),'scope':'Retail QEMU TCG filesystem preemption/contention/deferred kill on explicitly recorded SMP count; not complete M8 or physical-input/driver timeout acceptance','iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'kernel_debug_sha256':hashlib.sha256(kernel.read_bytes()).hexdigest(),'fixture':meta,'symbols':symbols,'checks':[]}
    def record(name,**details):
        result['checks'].append({'name':name,**details});(w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS '+name+' '+json.dumps(details),flush=True)
    (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('WORK '+str(w),flush=True)
    def read64(g,address):
        raw=g.req('human-monitor-command',**{'command-line':f'xp /1gx 0x{address:x}'})
        values=re.findall(r':\s*(0x[0-9a-fA-F]+)',raw);assert len(values)==1,raw;return int(values[0],16)
    def counters(g):return {name:read64(g,address) for name,address in symbols.items() if name!='fs_gate'}
    def owner(g):return read64(g,symbols['fs_gate'])>>32 # v:u32, owner:i32 (kernel x86_64 layout)
    def begin(g,line):
        g.visible('Sessione locale',120,faces=(0,));g.key('meta_l-k');g.type(line);g.key('ret',.2)
    def held(g):
        end=time.monotonic()+12
        while time.monotonic()<end:
            token=owner(g)
            if token:
                time.sleep(.06)
                if owner(g)==token:return token
            time.sleep(.04)
        raise AssertionError('No sustained filesystem owner observed during long operation')
    def overlay(g,label):
        assert owner(g),'Long operation ended before UI probe'
        start=time.monotonic();g.key('meta_l-spc');g.visible('Ricerca Spotlight',3)
        elapsed=time.monotonic()-start;still=owner(g);assert still,'UI result only appeared after owner released'
        g.shot(label);g.key('esc');record(label,seconds_enter_shortcut_to_pixels=round(elapsed,3),owner_during_result=still)
    def command(g,line,expected):
        g.key('meta_l-k');g.cmd(line,expected,timeout=180);record(line,enter_to_expected_pixels_seconds=round(g.last_command_seconds,3))
    try:
        with QA(iso,w,ev,'fsgate',live=True,launcher=launcher) as g:
            g.enroll(name='GateQA');g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale');time.sleep(.6)
            initial=counters(g);record('boot retail and initial counters',smp=smp,counters=initial)
            # A killed gate owner must continue kernel cleanup, never ring 3.
            begin(g,'hdiutil verify /Volumes/disk0s1/long.dmg');token=held(g)
            overlay(g,'01-input-during-verify');mid=counters(g);assert mid['fs_gate_switches']>initial['fs_gate_switches']
            g.key('ctrl-c');g.visible('Sessione locale',20,faces=(0,));after_kill=counters(g)
            assert after_kill['fs_gate_kill_deferrals']>initial['fs_gate_kill_deferrals'],after_kill
            record('Ctrl-C delivered while filesystem continuation pinned',owner_before=token,counters=after_kill)
            command(g,'hdiutil info','Nessuna immagine collegata.')
            # Another terminal issues a filesystem call behind the long owner.
            before_wait=counters(g);begin(g,'hdiutil verify /Volumes/disk0s1/long.dmg');held(g)
            g.key('meta_l-n');time.sleep(.8)
            command(g,'ls /Volumes','disk0s1');after_wait=counters(g)
            assert after_wait['fs_gate_waits']>before_wait['fs_gate_waits'],after_wait
            record('Second terminal filesystem contender completed',smp=smp,counters=after_wait)
            # Full attach and 129MiB payload hash, not merely container signature.
            begin(g,'hdiutil attach /Volumes/disk0s1/long.dmg');held(g);overlay(g,'02-input-during-attach')
            g.visible('Immagine collegata in sola lettura.',180);record('Attach >128MiB decoded ISO completed')
            command(g,'shasum -a 256 /Volumes/disk1s1/bulk.bin',meta['file_sha256']);g.shot('03-129MiB-hash')
            command(g,'hdiutil detach disk1','Immagine scollegata.');command(g,'hdiutil info','Nessuna immagine collegata.')
            final=counters(g)
            if usb:assert final['usb_executor_submitted']>initial['usb_executor_submitted'] and final['usb_executor_submitted']==final['usb_executor_completed'] and not final['usb_executor_irqoff_rejected']
            record('Final counters',counters=final)
        after=hashlib.sha256(disk.read_bytes()).hexdigest();assert after==before
        result.update(status='pass',source_disk_sha256_before_after=after)
    except Exception as error:
        result.update(status='fail',error=repr(error),traceback=traceback.format_exc());raise
    finally:
        (w/'result.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2),flush=True)
if __name__=='__main__':main()
