#!/bin/bash
# Five unsanitized O2 CPU/work samples per codec; separate sanitizer check.
# No absolute host CPU threshold, guest/disk cold cache, FPS or hardware claim.
set -euo pipefail
cd "$(dirname "$0")/.."
D=${1:-$(mktemp -d /var/tmp/tmc-stream-perf-XXXXXXXX)}
case "$D/" in /home/user/*) echo 'Use external output' >&2;exit 2;;esac
mkdir -p "$D";if [[ $# == 0 ]];then trap 'rm -rf "$D"' EXIT;fi
python3 tools/build-image-codecs.py "$D"
python3 - "$D" <<'PY'
from pathlib import Path
import bz2,hashlib,lzma,lzfse,sys,zlib
p=Path(sys.argv[1]);pattern=hashlib.shake_256(b'M8 measured immutable-stream workload v1').digest(65536);data=pattern*64;(p/'pattern').write_bytes(pattern)
for name,encoded in [('adc',b''.join(bytes([255])+data[j:j+128] for j in range(0,len(data),128))),('zlib',zlib.compress(data)),('bzip',bz2.compress(data)),('xz',lzma.compress(data,check=lzma.CHECK_CRC64)),('lzfse',lzfse.compress(data))]:(p/name).write_bytes(encoded)
PY
S=(tests/image_stream_performance_host.c storage/image_stream.c storage/image_codecs.c storage/image_checksums.c kernel/string.c "$D/k-image-codecs.o")
gcc -O2 -g -fno-builtin -fno-pie -no-pie -Iinclude -Iarch "${S[@]}" -o "$D/perf"
: > "$D/samples.jsonl"
for item in 'adc 0x80000004' 'zlib 0x80000005' 'bzip 0x80000006' 'xz 0x80000008' 'lzfse 0x80000007';do
 read -r name type <<< "$item";"$D/perf" "$D/$name" "$D/pattern" 4194304 "$type" 5 | tee -a "$D/samples.jsonl"
done
# Memory/UB checks are deliberately excluded from performance aggregates.
: > "$D/sanitizer.jsonl"
gcc -O1 -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch "${S[@]}" -o "$D/sanitized"
for item in 'adc 0x80000004' 'zlib 0x80000005' 'bzip 0x80000006' 'xz 0x80000008' 'lzfse 0x80000007';do
 read -r name type <<< "$item";ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/sanitized" "$D/$name" "$D/pattern" 4194304 "$type" 1 >> "$D/sanitizer.jsonl"
done
python3 - "$D" <<'PY'
from pathlib import Path
import hashlib,json,math,statistics,sys
p=Path(sys.argv[1]);rows=[json.loads(x) for x in (p/'samples.jsonl').read_text().splitlines()];assert len(rows)==25;summary={}
for codec in sorted({r['codec'] for r in rows}):
 group=[r for r in rows if r['codec']==codec];assert len(group)==5
 assert all(r['validation_source_bytes']==r['encoded_bytes'] and r['forward_source_bytes']<=r['encoded_bytes'] and r['warm_source_bytes']==0 for r in group)
 summary[str(codec)]={k:dict(n=5,median=statistics.median(v),p95_nearest_rank=sorted(v)[math.ceil(.95*len(v))-1],maximum=max(v)) for k in group[0] if k.endswith(('_ns','_bytes','_calls','allocation')) and (v:=[r[k] for r in group])}
result=dict(passed=True,scope='In-memory encoded-source HOST O2 process CPU and monotonic call time. Fresh decoder validation, sequential, warm tail, deterministic random seek, rewind, close/open descriptor-switch MODEL. Not manager run-switch integration, disk cold cache, guest latency, FPS or physical hardware.',samples_per_codec=5,p95_note='n=5 empirical p95=max; not a robust tail estimate',correctness='Every returned window compared to independent encoder pattern; complete pre-output validation, bounded source work, zero warm source reads, no allocation leaks. Separate ASan/UBSan pass; codec objects not instrumented.',fixtures={n:hashlib.sha256((p/n).read_bytes()).hexdigest() for n in ['pattern','adc','zlib','bzip','xz','lzfse']},summary=summary)
(p/'result.json').write_text(json.dumps(result,indent=2)+'\n');print('PASS stream performance: five codecs x five O2 samples; separate sanitizer gates; correctness and bounded-source-work criteria pass, no absolute CPU-speed acceptance')
PY
