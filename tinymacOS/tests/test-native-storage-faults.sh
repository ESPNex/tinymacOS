#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-native-faults-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -no-pie -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/native_storage_fault_host.c kernel/string.c -Wl,--gc-sections -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test"
done
bash tests/test-fs-gate.sh
bash tests/test-nvme.sh
