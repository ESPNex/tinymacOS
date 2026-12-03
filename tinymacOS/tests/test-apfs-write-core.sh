#!/bin/bash
# Host-only APFS metadata serializer tests; no block device or disk image used.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apfs-write-core-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_write_core_host.c storage/apple_unicode.c crypto/sha256.c kernel/string.c -Wl,--gc-sections -o "$D/core"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/core"
done
