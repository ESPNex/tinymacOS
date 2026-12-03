#!/bin/bash
# Actual FS2 runtime + source + image manager; host platform/lock boundaries.
# Fixtures from test-image8-manager.sh; encoder dependency lzfse==0.4.2 there.
set -euo pipefail
cd "$(dirname "$0")/.."
fixtures=${1:?Usage: test-image-source-lifetime.sh /var/tmp/manager-fixtures}
fixtures=$(realpath "$fixtures")
D=$(mktemp -d /var/tmp/tmc-image-lifetime-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tools/build-image-codecs.py "$D"
for mode in ubsan-stack asan-memory;do
 flags=(-fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc -O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -Iinclude -Iarch "${flags[@]}" tests/image_source_lifetime_host.c storage/image8.c storage/image_set.c storage/image_checksums.c storage/image_codecs.c storage/image_stream.c storage/iso9660.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/foreignfs.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c "${stack[@]}" "$D/k-image-codecs.o" -Wl,--gc-sections -o "$D/$mode"
 echo "CASE $mode actual FS2 snapshot/native lifetime"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$fixtures/bulk/lzfse.dmg" "$fixtures/bulk/pattern.bin" "$fixtures"
done
