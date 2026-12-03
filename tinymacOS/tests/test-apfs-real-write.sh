#!/bin/bash
# Point 4: one real APFS write on a disposable copy, checked before and after.
#
# The fixture is generated into a temporary directory; the write driver commits a
# genuine metadata transaction (new XID, ephemeral objects relocated into the
# checkpoint-data ring, new checkpoint map chain, new container superblock) into
# that copy. apfsck and fsapfsinfo must accept the image both before and after.
#
# Nothing here touches a real disk or a user's container: the image is a file
# created moments earlier and deleted on exit.
set -euo pipefail
cd "$(dirname "$0")/.."

D=$(mktemp -d /var/tmp/tmc-apfs-real-write-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-apfs-write-fixture.py "$D/copy.img" "Test APFS" >/dev/null
cp "$D/copy.img" "$D/pristine.img"

echo "== before: independent checkers on the pristine fixture"
bash tests/check-apfs-write-profile.sh "$D/copy.img"
sha256sum "$D/copy.img" | awk '{print "   sha256 " $1}'

python3 tools/build-image-codecs.py "$D" >/dev/null
gcc -O1 -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Iinclude -Iarch tests/apfs_write_real_host.c storage/apple_compression.c storage/apple_unicode.c \
    storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c \
    "$D/k-image-codecs.o" -o "$D/write_real"

echo "== real write"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/write_real" "$D/copy.img"

echo "== the image must actually have changed"
before=$(sha256sum "$D/pristine.img" | awk '{print $1}')
after=$(sha256sum "$D/copy.img" | awk '{print $1}')
[ "$before" != "$after" ] || { echo "FAIL image is byte-identical; no write happened" >&2; exit 1; }
echo "PASS image changed: ${before:0:16}... -> ${after:0:16}..."

echo "== after: independent checkers must still accept the written image"
bash tests/check-apfs-write-profile.sh "$D/copy.img"

echo "PASS one real APFS metadata transaction, apfsck clean before and after"
