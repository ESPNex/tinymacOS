#!/bin/bash
# Actual manager run-switch supplementary PERF-01 gate, no model substitution.
set -euo pipefail
ROOT=/home/user/tinymacOS
HERE=/home/user/workspace/local-10.3/macroblocco-8
D=${1:?external output directory};ISO_ORACLE=${2:?bulk ISO oracle}
case "$D/" in /var/tmp/*) ;; *) exit 2;;esac
mkdir -p "$D"
cd "$ROOT"
python3 "$HERE/m8-make-manager-switch.py" "$D" "$ISO_ORACLE"
python3 tools/build-image-codecs.py "$D"
SRC=("$HERE/m8-manager-switch-host.c" storage/{image8,image_set,image_checksums,image_codecs,image_stream,iso9660,hfs,apfs,apple_unicode,apple_compression,foreignfs,tmcbfs2,partition,maintenance}.c crypto/sha256.c kernel/string.c)
FLAGS=(-g -fno-builtin -fno-pie -no-pie -ffunction-sections -fdata-sections -Iinclude -Iarch -Wl,--gc-sections -Wl,--wrap=calloc,--wrap=free)
gcc -O2 "${FLAGS[@]}" "${SRC[@]}" arch/image_stack.S "$D/k-image-codecs.o" -o "$D/perf"
"$D/perf" "$D/switch.dmg" "$ISO_ORACLE" 5 | tee "$D/samples.jsonl"
# Genuine source-stack path with UBSan; separate ASan ordinary-stack memory
# check. Upstream codec object remains its pinned freestanding build.
gcc -O1 -fsanitize=undefined -fno-omit-frame-pointer "${FLAGS[@]}" "${SRC[@]}" arch/image_stack.S "$D/k-image-codecs.o" -o "$D/ubsan"
UBSAN_OPTIONS=halt_on_error=1 "$D/ubsan" "$D/switch.dmg" "$ISO_ORACLE" 1 > "$D/ubsan.jsonl"
gcc -O1 -fsanitize=address,undefined -fno-omit-frame-pointer -DIMAGE8_HOST_ASAN "${FLAGS[@]}" "${SRC[@]}" "$D/k-image-codecs.o" -o "$D/asan"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/asan" "$D/switch.dmg" "$ISO_ORACLE" 1 > "$D/asan.jsonl"
python3 - "$D" <<'PY'
from pathlib import Path
import json,statistics,sys
p=Path(sys.argv[1]);rows=[json.loads(s) for s in (p/'samples.jsonl').read_text().splitlines()];assert len(rows)==25
summary={}
for codec in ['adc','zlib','bzip','xz','lzfse']:
 group=[r for r in rows if r['codec']==codec];assert len(group)==5
 summary[codec]={k:dict(n=5,median=statistics.median(v),p95=max(v),maximum=max(v)) for k in group[0] if k not in ['codec','sample'] and (v:=[r[k] for r in group])}
for mode in ['ubsan','asan']:assert len((p/(mode+'.jsonl')).read_text().splitlines())==5
(p/'result.json').write_text(json.dumps(dict(passed=True,scope='Actual ImageCache + ImageSource + image8_read range selection + decoded_read distinct-run replacement and streaming cursor. Ten-run mixed-codec ISO from independent encoder; exact positional oracle, n5 rotated-order per codec. NOT a close/open descriptor model. No guest/physical timing, true OS-cache coldness or overall61gate claim.',clock='HOST CLOCK_PROCESS_CPUTIME_ID; wrapper allocator accounting overhead retained, input source is a host file double',heap_scope='Requested calloc payload bytes through host image_mem allocation domain; excludes allocator metadata, unrelated libc and test oracle buffers; not RSS',integrity='Every returned window exact, zero additional backing calls on immediate warm window, real run identities asserted across switches, OOM read failure/retry, EOF, complete detach cleanup each trial; separate UBSan genuine stack and ASan ordinary-stack gates',p95_note='n5 nearest-rank p95=max, not a robust tail estimate',summary=summary),indent=2)+'\n')
print('PASS actual manager run-switch: 25 O2 samples + 5 real-stack UBSan + 5 ordinary-stack ASan; all source/heap ownership released')
PY
