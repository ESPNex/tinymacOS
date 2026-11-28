#!/bin/bash
# Native APFS authored layout/sanitizer gate, not authentic Apple certification.
set -euo pipefail
cd "$(dirname "$0")/.."
D=${TMC_APFS_WORK:-$(mktemp -d /var/tmp/tmc-apfs-advanced-XXXXXXXX)}
case "$D/" in /home/user/*) echo 'External fixtures required' >&2;exit 2;;esac
mkdir -p "$D"
if [[ -z ${TMC_APFS_WORK:-} ]];then trap 'rm -rf "$D"' EXIT;fi
python3 tests/make-apfs-advanced-fixtures.py "$D"
sha256sum "$D"/*.img > "$D/before.sha256"
python3 tools/build-image-codecs.py "$D"
for opt in -O1 -O2;do
 flags=("$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch)
 sources=(storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o")
 gcc "${flags[@]}" tests/apfs_hash_host.c crypto/sha256.c -o "$D/hash"
 "$D/hash" > "$D/hashes.txt"
 python3 - "$D/hashes.txt" <<'CHECK_HASH'
import hashlib,sys
rows=open(sys.argv[1]).read().splitlines()
assert len(rows)==56
for row in rows:
    kind,n,value=row.split();n=int(n)
    assert value==hashlib.new(['sha256','sha512_256','sha384','sha512'][int(kind)-1],bytes((j*17+23)&255 for j in range(n))).hexdigest()
print('PASS 56 SHA-2 boundary vectors against independent hashlib')
CHECK_HASH
 gcc "${flags[@]}" tests/apfs_advanced_host.c "${sources[@]}" -o "$D/advanced"
 gcc "${flags[@]}" tests/apple_volumes_host.c "${sources[@]}" -o "$D/ordinary"
 for file in "$D"/apfs-sealed-*.img "$D"/apfs-fext-bad.img "$D"/apfs-snapshot*.img "$D"/apfs-firmlink*.img;do
  name=$(basename "$file" .img);echo "CASE $opt $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/advanced" "$file" "$name"
  if [[ $name == apfs-sealed-* && $name != *bad ]];then
   ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/ordinary" "$file" apfs
  fi
 done
done
sha256sum --check "$D/before.sha256"
