#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-ntfs04-XXXXXXXX);trap 'rm -rf "$D"' EXIT
python3 tests/make-ntfs04-fixture.py "$D"
for opt in -O1 -O2; do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude tests/ntfs04_attribute_list_host.c kernel/string.c -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/ntfs04-multirecord.ntfs"
done
