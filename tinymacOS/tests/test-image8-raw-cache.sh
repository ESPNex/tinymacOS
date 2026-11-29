#!/bin/bash
# Bounded source I/O on the actual manager + journal replay path; not VM latency.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-raw-cache-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-hfs-journal-fixtures.py "$D/fixtures"
python3 tools/build-image-codecs.py "$D"
for mode in ubsan-stack asan-memory;do
 flags=(-fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc -O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -DCHECK_RAW_CACHE_BOUND -Iinclude -Iarch "${flags[@]}" tests/image8_raw_cache_host.c storage/{image8,image_set,image_checksums,image_codecs,image_stream,iso9660,hfs,apfs,apple_unicode,apple_compression,foreignfs,tmcbfs2,partition,maintenance}.c crypto/sha256.c kernel/string.c "${stack[@]}" "$D/k-image-codecs.o" -Wl,--gc-sections -o "$D/$mode"
 echo "CASE $mode journal partial-overlap working-set"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$D/fixtures/journal-partial-overlap.img"
done
