#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apfs-owner-index-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_owner_index_host.c kernel/string.c -Wl,--gc-sections -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test"
done
