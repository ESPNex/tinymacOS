#!/bin/bash
# The APFS namespace mutators named in include/foreign_volume.h, on a disposable
# fixture. These entry points are held out of fs/volumes.c by the gate in
# docs/APFS-NATIVE-REPLACEMENT.md, so their contract is pinned here: what they
# refuse, that a refusal leaves the image untouched, and that the one operation
# the composer can commit really commits.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apfs-ops-XXXXXXXX); trap 'rm -rf "$D"' EXIT

python3 tests/make-apfs-write-fixture.py "$D/fixture.img" >/dev/null
python3 tools/build-image-codecs.py "$D"

for opt in -O1 -O2;do
 flags=("$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch)
 gcc "${flags[@]}" tests/apfs_ops_host.c \
     storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c \
     storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" \
     -o "$D/ops"
 # Every run starts from an unwritten copy of the fixture.
 cp "$D/fixture.img" "$D/work.img"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 \
     "$D/ops" "$D/work.img" "/Volume 1/hello.txt"
done
