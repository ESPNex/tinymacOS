#!/bin/bash
# Authored native Fusion integration + external-pin full data hash audit.
# NOT authentic Fusion/SSV, Apple signature validation or guest acceptance.
set -euo pipefail
cd "$(dirname "$0")/.."
D=${TMC_FUSION_WORK:-$(mktemp -d /var/tmp/tmc-fusion-seal-XXXXXXXX)}
case "$D/" in /home/user/*) exit 2;;esac
mkdir -p "$D";if [[ -z ${TMC_FUSION_WORK:-} ]];then trap 'rm -rf "$D"' EXIT;fi
python3 tests/make-apfs-fusion-seal-fixtures.py "$D"
sha256sum "$D"/*.img "$D"/*.tier2 "$D"/*.anchor > "$D/before.sha256"
python3 tools/build-image-codecs.py "$D"
for mode in ubsan-stack asan-memory;do
 flags=(-O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -Iinclude -Iarch -fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc "${flags[@]}" tests/image8_manager_host.c storage/image8.c storage/image_set.c storage/image_checksums.c storage/image_codecs.c storage/image_stream.c storage/iso9660.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/foreignfs.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c "${stack[@]}" "$D/k-image-codecs.o" -Wl,--gc-sections -o "$D/$mode"
 for file in "$D"/fusion-*.img;do
  name=$(basename "$file" .img);echo "CASE $mode $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$file" "$name"
 done
 for file in "$D"/udif-*.img;do
  name=$(basename "$file" .img);kind=apfs-udif;[[ $name != *bad ]] || kind=corrupt;echo "CASE $mode $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$file" "$kind"
 done
done
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_seal_host.c storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/seal"
 for file in "$D"/seal-covered-*.img;do
  name=$(basename "$file" .img);echo "CASE seal $opt $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/seal" "$file" "${file%.img}.anchor" "$name"
 done
done
sha256sum --check "$D/before.sha256"
