#!/bin/bash
# The in-tree APFS formatter must produce a container that independent checkers
# accept, and that its own reader can then read back.
#
# Everything happens in a temporary directory. No device is opened.
set -euo pipefail
cd "$(dirname "$0")/.."

APFSCK=${APFSCK:-/usr/sbin/apfsck}
FSAPFSINFO=${FSAPFSINFO:-fsapfsinfo}
command -v "$APFSCK" >/dev/null || { echo "FAIL apfsck not found ($APFSCK)" >&2; exit 1; }
command -v "$FSAPFSINFO" >/dev/null || { echo "FAIL fsapfsinfo not found" >&2; exit 1; }

D=$(mktemp -d /var/tmp/tmc-apfs-format-XXXXXXXX);trap 'rm -rf "$D"' EXIT

gcc -O1 -g -fno-builtin -fno-pie -no-pie -Iinclude -Iarch \
    tests/apfs_format_host.c storage/apfs_format.c -o "$D/format"

# The fixture generator is the certified reference for this geometry.
python3 tests/make-apfs-write-fixture.py "$D/reference.img" "Test APFS" >/dev/null

echo "== format an 8 MiB container from nothing"
"$D/format" "$D/formatted.img" "Test APFS"

echo "== apfsck"
for mode in "" "-c" "-cuw"; do
    "$APFSCK" $mode "$D/formatted.img"
    echo "PASS apfsck ${mode:-<plain>}"
done

echo "== fsapfsinfo must see one volume with the label we passed"
out=$("$FSAPFSINFO" "$D/formatted.img" 2>&1)
echo "$out" | grep -q "Number of volumes" || { echo "FAIL fsapfsinfo rejected the image" >&2; echo "$out" >&2; exit 1; }
echo "$out" | grep -qF "Test APFS" || { echo "FAIL volume label missing" >&2; echo "$out" >&2; exit 1; }
echo "PASS fsapfsinfo"

echo "== the in-tree reader must accept its own output"
python3 tools/build-image-codecs.py "$D" >/dev/null
gcc -O1 -g -fno-builtin -fno-pie -no-pie -Iinclude -Iarch \
    tests/apfs_write_preflight_host.c storage/hfs.c storage/apfs.c \
    storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c \
    storage/image_checksums.c crypto/sha256.c kernel/string.c \
    "$D/k-image-codecs.o" -o "$D/preflight"
"$D/preflight" "$D/formatted.img" allow

echo "== only the volume superblock may differ from the certified layout"
python3 - "$D/formatted.img" "$D/reference.img" <<'PY'
import sys
a = open(sys.argv[1], 'rb').read()
b = open(sys.argv[2], 'rb').read()
bs = 4096
assert len(a) == len(b) == 8 << 20, "unexpected image size"
differing = []
for blk in range(len(a) // bs):
    if a[blk*bs:(blk+1)*bs] != b[blk*bs:(blk+1)*bs]:
        differing.append(blk)
# Block 63 is the volume superblock: label, uuid and formatted_by live there.
other = [b_ for b_ in differing if b_ != 63]
if other:
    sys.exit(f"FAIL unexpected differing blocks: {other}")
print(f"PASS only block 63 differs (volume superblock): {differing}")
PY

echo "== the formatter must refuse unsafe inputs without writing"
gcc -O1 -g -Iinclude -Iarch tests/apfs_format_refusals.c storage/apfs_format.c -o "$D/refusals"
"$D/refusals"

echo "PASS the in-tree formatter produces a certified APFS container"
