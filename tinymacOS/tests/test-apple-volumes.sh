#!/bin/bash
# M8.2 ordinary RO path, authored structural volumes: not full compatibility.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apple-volumes-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-apple-volume-fixtures.py "$D"
python3 tools/build-image-codecs.py "$D"
gcc -O2 -shared -fPIC vendor/libzbitmap/libzbitmap.c -o "$D/encoder.so"
for type in 13 14;do python3 tests/make-apple-volume-fixtures.py "$D/zbm$type" "$D/encoder.so" "$type";done
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apple_volumes_host.c storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/check"
 for item in 'hfsplus hfs' 'hfs-directory-links hfs-links' 'hfsx hfsx' 'apfs apfs' 'apfs-long-label apfs-long' 'apfs-branch apfs' 'apfs-checkpoint-tree apfs-cp' 'apfs-checkpoint-cycle apfs-bad' 'apfs-bad-omap-subtype apfs-bad' 'hfs-dirty hfs-bad' 'hfs-bad-node hfs-bad' 'apfs-bad-checksum apfs-bad' 'apfs-encrypted apfs-bad';do
  read -r name kind <<< "$item";echo "CASE $opt $name $kind"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check" "$D/$name.img" "$kind"
 done
 for type in 13 14;do
  for item in 'hfsplus hfs' 'apfs apfs';do
   read -r name kind <<< "$item";echo "CASE $opt decmpfs$type $name"
   ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check" "$D/zbm$type/$name.img" "$kind"
  done
 done
done
# Upstream codec objects are pinned, freestanding and uninstrumented.
