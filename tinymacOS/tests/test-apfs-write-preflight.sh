#!/bin/bash
# Inspection-only APFS writer profile gate. Authored disposable fixtures;
# never tests or enables filesystem mutation.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apfs-write-profile-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-apple-volume-fixtures.py "$D"
python3 tests/make-apfs-advanced-fixtures.py "$D/advanced"
python3 tests/make-apfs-fusion-seal-fixtures.py "$D/features"
python3 tools/build-image-codecs.py "$D"
# Independent structural gate: two third-party APFS readers must accept the
# profile before this test is allowed to call its own reader's verdict clean.
bash tests/check-apfs-write-profile.sh "$D/apfs-write-profile.img"
sha256sum "$D"/*.img "$D"/advanced/*.img "$D"/features/*.img "$D"/features/*.tier2 > "$D/before.sha256"
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_write_preflight_host.c storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/preflight"
 for item in 'apfs-write-profile allow' 'apfs refuse' 'apfs-encrypted refuse' 'apfs-bad-checksum refuse' 'apfs-write-profile readonly' 'advanced/apfs-snapshot refuse' 'features/seal-covered-1 refuse' 'features/fusion-clean refuse';do
  read -r name mode <<< "$item";echo "CASE $opt $name $mode"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/preflight" "$D/$name.img" "$mode"
 done
done
sha256sum --check "$D/before.sha256"
