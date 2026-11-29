#!/bin/bash
# External genuine sealed macOS corpus. No Apple payloads redistributed.
# Prerequisites: range-extracted macOS13.5/22G74 AppCryptex + root_hash + manifest.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $# -ge 2 ]] || { echo "Usage: $0 EXTERNAL_CORPUS CODECS_OBJECT [EXTERNAL_OUTPUT]" >&2;exit 2; }
corpus=$(realpath "$1");codecs=$(realpath "$2");D=${3:-$(mktemp -d /var/tmp/tmc-real-seal-XXXXXXXX)}
case "$D/" in /home/user/*) exit 2;;esac
mkdir -p "$D";if [[ $# -lt 3 ]];then trap 'rm -rf "$D"' EXIT;fi
python3 - "$corpus" "$D" <<'PY'
from pathlib import Path
import sys,hashlib,plistlib,struct,json
c,o=map(Path,sys.argv[1:]);name='mac-096-63034-082.dmg';image=(c/name).read_bytes();root=(c/(name+'.root_hash')).read_bytes();manifest=(c/'mac-BuildManifest.plist').read_bytes()
assert hashlib.sha256(image).hexdigest()=='d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe'
assert hashlib.sha256(root).hexdigest()=='80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343'
assert hashlib.sha256(manifest).hexdigest()=='09e3d094f126bbc8d530aa230159b8d3077f3e193520a8e2b3b273e799d63834'
m=plistlib.loads(manifest);digests=[x['Manifest']['Cryptex1,AppOS']['Digest'] for x in m['BuildIdentities'] if 'Cryptex1,AppOS' in x['Manifest']];assert hashlib.sha384(image).digest() in digests
h=bytes.fromhex('fbad188f666c71421947d4bdf2566f72fa4b67b7608864bde3994c0b359da1e7');assert root[37:69]==h
# UUID is a known corpus pin, never inferred from the image under test.
(o/'external.anchor').write_bytes(bytes.fromhex('a43d0f934a994e19891861e24ca58ef8')+h.ljust(64,b'\0')+struct.pack('<QII',0,1,32))
marker=bytes.fromhex('08000000d10200005a424d09');assert image.count(marker)==1
(o/'tamper-offset').write_text(str(image.index(marker)+24))
(o/'provenance.json').write_text(json.dumps({'release_ready':False,'image_sha256':hashlib.sha256(image).hexdigest(),'manifest_digest_matches':True,'root_hash_separate':True,'signer_verified':False,'source':'https://updates.cdn-apple.com/2023SummerFCS/fullrestores/032-69606/D3E05CDF-E105-434C-A4A1-4E3DC7668DD0/UniversalMac_13.5_22G74_Restore.ipsw','zip_member':'096-63034-082.dmg','scope':'Genuine macOS sealed corpus, externally pinned full logical data audit; not Apple Image4 signature/policy authentication'},indent=2)+'\n')
PY
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_real_seal_host.c storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$codecs" -o "$D/seal-${opt#-}"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/seal-${opt#-}" "$corpus/mac-096-63034-082.dmg" "$D/external.anchor" "$(cat "$D/tamper-offset")"
done
