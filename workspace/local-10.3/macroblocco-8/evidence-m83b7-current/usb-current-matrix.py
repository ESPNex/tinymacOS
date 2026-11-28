from pathlib import Path
import subprocess,json,time,hashlib,sys
root=Path('/home/user/tinymacOS');out=Path('/var/tmp/tmc-m8-final');build=out/'current-build';iso=build/'tinymacOS-10.2.6-x86_64.iso';kernel=build/'kernel.debug';fixture=out/'manager-fixtures'
rows=[];commands=[]
for kind in ('xhci','ehci'):
    commands += [('timeout-'+kind,['tests/usb_executor_fault_guest.py',str(iso),str(kernel),str(fixture),kind])]
    commands += [('storage-'+kind,[str(out/'usb8_storage_guest.py'),str(iso),kind])]
    commands += [('gate-'+kind,['tests/fs_gate_guest.py',str(iso),str(kernel),'/var/tmp/tmc-perimetro/long-fixture',kind])]
    commands += [('cancel-'+kind,['tests/usb_executor_fault_guest.py',str(iso),str(kernel),str(fixture),kind,'--cancel-unplug'])]
for name,args in commands:
    start=time.monotonic();log=out/('current-usb-'+name+'.log');print('START '+name,flush=True)
    with log.open('wb') as f:
        r=subprocess.run([sys.executable,'-u',*args],cwd=root,stdout=f,stderr=subprocess.STDOUT)
    row={'name':name,'exit':r.returncode,'seconds':round(time.monotonic()-start,3),'log':log.name,'log_sha256':hashlib.sha256(log.read_bytes()).hexdigest()};rows.append(row)
    (out/'current-usb-results.json').write_text(json.dumps({'iso_sha256':hashlib.sha256(iso.read_bytes()).hexdigest(),'kernel_debug_sha256':hashlib.sha256(kernel.read_bytes()).hexdigest(),'scope':'Sequential current-ISO software/QEMU USB executor regressions; no physical hardware certification','runs':rows},indent=2)+'\n')
    print(('PASS ' if r.returncode==0 else 'FAIL ')+name,flush=True)
raise SystemExit(any(r['exit'] for r in rows))
