#!/bin/bash
# M8.3b.1 cursor component gate. No guest/scheduler/IRQ latency certification.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-stream83-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tools/build-image-codecs.py "$D"
python3 - "$D" <<'PY'
from pathlib import Path
import bz2,hashlib,lzma,sys,zlib,lzfse,struct
p=Path(sys.argv[1]);pattern=hashlib.shake_256(b'M8.3b independent stream fixture').digest(65536)
(p/'pattern').write_bytes(pattern);data=pattern*64
adc=b''.join(bytes((0xff,))+data[j:j+128] for j in range(0,len(data),128))
for name,encoded in [('adc',adc),('zlib',zlib.compress(data)),('bzip',bz2.compress(data)),('xz',lzma.compress(data,check=lzma.CHECK_CRC64)),('lzfse',lzfse.compress(data)),('lzfse-raw',b'bvx-'+struct.pack('<I',len(data))+data+b'bvx$')]:(p/name).write_bytes(encoded)
large_pattern=bytes((j*17+23)&255 for j in range(65536));(p/'large-pattern').write_bytes(large_pattern)
block=lzfse.compress(large_pattern[:2048]);assert block.startswith(b'bvxn') and block.endswith(b'bvx$')
(p/'lzfse-lzvn').write_bytes(block[:-4]*2048+b'bvx$')
large_fse=lzfse.compress(large_pattern*16);assert large_fse.startswith(b'bvx2') and large_fse.endswith(b'bvx$')
(p/'large-lzfse').write_bytes(large_fse[:-4]*129+b'bvx$')
z=zlib.compressobj()
with (p/'large-zlib').open('wb') as out:
    for j in range(129*16):out.write(z.compress(large_pattern))
    out.write(z.flush())
PY
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/image_stream_host.c storage/image_stream.c storage/image_codecs.c storage/image_checksums.c kernel/string.c "$D/k-image-codecs.o" -o "$D/test"
 for item in 'adc 0x80000004' 'zlib 0x80000005' 'bzip 0x80000006' 'xz 0x80000008' 'lzfse 0x80000007' 'lzfse-raw 0x80000007';do
  read -r name type <<< "$item";echo "CASE $opt $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/$name" "$D/pattern" 4194304 "$type" normal
 done
 echo "CASE $opt LZFSE LZVN blocks"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/lzfse-lzvn" "$D/large-pattern" 4194304 0x80000007 normal
 echo "CASE $opt 129MiB zlib"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/large-zlib" "$D/large-pattern" 135266304 0x80000005 large
 echo "CASE $opt 129MiB LZFSE"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/large-lzfse" "$D/large-pattern" 135266304 0x80000007 large
done
# Sanitizers cover our cursor/adapters, not the pinned freestanding codec objects.
