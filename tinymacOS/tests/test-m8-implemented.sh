#!/bin/bash
# Broad host regression of implemented M8 and dependencies. NOT final M8:
# no hardware, guest live/Recovery/installed matrix, UI pixels or timing proof.
# Run with prepared external toolchain/fixtures; keep detailed logs externally.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(realpath -m "${1:?external output directory required}")
case "$D/" in /home/user/*) echo 'Keep full logs outside persisted workspace' >&2;exit 2;;esac
mkdir -p "$D"
python3 - "$D" "${2:-${TMC_M8_FIXTURES:-}}" <<'PY'
from pathlib import Path
import hashlib,json,os,subprocess,sys,time
root=Path.cwd();out=Path(sys.argv[1]);results=[]
fixtures=Path(sys.argv[2]).resolve() if sys.argv[2] else None
if not fixtures or not (fixtures/'bulk/lzfse.dmg').is_file():
    raise SystemExit('Pass generated image8-manager fixtures as the second argument (or TMC_M8_FIXTURES)')
def fingerprint():
    return {str(p.relative_to(root)):hashlib.sha256(p.read_bytes()).hexdigest() for p in sorted(root.rglob('*')) if p.is_file() and p.suffix in ('.c','.h','.S','.inc','.py','.sh','.json') and '__pycache__' not in p.parts}
before=fingerprint();(out/'sources-before.json').write_text(json.dumps(before,indent=2)+'\n')
suites=['10.3-foundation','appearance8','mc8-optics','drag8','finder-menus','finder-transfers','diskutility-catalogue','rename-dialog','browser-pages','boot-default','boot-display','firmware-boot','installer-flow','gop-modes','home-identity','disk-identifier','diskedit','partitions','large-disks','foreignfs','foreignfs-cache','fat-volume','ntfs-volume','ntfs-advanced','ntfs-streams-independent','namespace-wide','fs-gate','native-storage-faults','nvme','native4k-install','fs2-runtime','fs2-install','fs2-seed','fs2-convert','fs2-import','fs2-import-adapter','image-source-lifetime','image-stream','image-stream-performance','image8-checksums','image4','apple-ro-features','apple-volumes','apfs-advanced','apfs-owner-index','apfs-fusion-seal','hfs-journal','hfs-alias','lzbitmap','image8-manager','image8-raw-cache','usb-executor','usb8-storage','usb8-bulk','linux-usbcore','linux-usbcore-enumeration','linux-usbhid','linux-xhci','input-maintenance','legacy-offline','legacy-retirement']
# test-legacy-input.sh requires deliberately retired USB facade files. It is
# not a current implementation test and is NOT reported as passing. Canonical
# usbcore/usbhid, current input routing and retirement guards run above.
for suite in suites:
    started=time.monotonic();log=out/(suite+'.log')
    with log.open('wb') as f:
        args=['bash','tests/test-'+suite+'.sh']
        if suite=='image-source-lifetime':args.append(str(fixtures))
        if suite=='lzbitmap' and os.environ.get('TMC_LZBITMAP_CORPUS'):args.append(os.environ['TMC_LZBITMAP_CORPUS'])
        try:code=subprocess.run(args,stdout=f,stderr=subprocess.STDOUT,timeout=900).returncode
        except subprocess.TimeoutExpired:code=124
    row={'suite':suite,'exit':code,'seconds':round(time.monotonic()-started,3),'log':log.name,'sha256':hashlib.sha256(log.read_bytes()).hexdigest()}
    results.append(row);print(('PASS' if code==0 else 'FAIL')+' '+suite+' exit='+str(code),flush=True)
    (out/'results.json').write_text(json.dumps({'scope':'implemented M8 broad HOST regression only; not complete final acceptance','suites':results},indent=2)+'\n')
after=fingerprint();(out/'sources-after.json').write_text(json.dumps(after,indent=2)+'\n')
changed=sorted(k for k in before.keys()|after.keys() if before.get(k)!=after.get(k));(out/'source-changes.json').write_text(json.dumps(changed,indent=2)+'\n')
print('SOURCE_CHANGES',changed,flush=True)
raise SystemExit(1 if changed or any(r['exit'] for r in results) else 0)
PY
