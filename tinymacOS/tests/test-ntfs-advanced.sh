#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-ntfs-advanced-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-ntfs-advanced-fixtures.py "$D"
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude tests/ntfs_advanced_host.c kernel/string.c -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/advanced.ntfs"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "$D/test" "$D/fragmented-mft.ntfs"
done
# Dedicated NTFS-04 dependency-closure fixture/gate; also available standalone.
bash tests/test-ntfs04.sh
