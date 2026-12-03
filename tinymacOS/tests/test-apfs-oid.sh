#!/bin/bash
# Virtual object IDs: the ceiling advances and independent checkers agree.
#
# Phase 2 needs fresh object IDs for every COW node. This exercises the
# allocator on a disposable container and then asks two third-party readers
# whether the image is still sound. Nothing here touches a real disk.
set -euo pipefail
cd "$(dirname "$0")/.."

D=$(mktemp -d /var/tmp/tmc-apfs-oid-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-apfs-write-fixture.py "$D/img" "Test APFS" >/dev/null
cp "$D/img" "$D/pristine.img"
cp "$D/img" "$D/copy.img"

echo "== before: independent checkers"
bash tests/check-apfs-write-profile.sh "$D/copy.img"

python3 tools/build-image-codecs.py "$D" >/dev/null
gcc -O1 -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Iinclude -Iarch tests/apfs_oid_host.c storage/apple_compression.c storage/apple_unicode.c \
    storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c \
    "$D/k-image-codecs.o" -o "$D/oid"

echo "== allocate and publish"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/oid" "$D/copy.img"

echo "== the image must actually have changed"
before=$(sha256sum "$D/pristine.img" | awk '{print $1}')
after=$(sha256sum "$D/copy.img" | awk '{print $1}')
[ "$before" != "$after" ] || { echo "FAIL image is byte-identical; nothing was written" >&2; exit 1; }
echo "PASS image changed: ${before:0:16}... -> ${after:0:16}..."

echo "== after: the same independent checkers must still accept it"
bash tests/check-apfs-write-profile.sh "$D/copy.img"

echo "PASS object-ID ceiling advanced, apfsck and fsapfsinfo clean before and after"
