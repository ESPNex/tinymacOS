#!/bin/bash
# Failure-injected APFS staged block transaction on disposable memory only.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apfs-tx-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/apfs_tx_host.c -Wl,--gc-sections -o "$D/tx"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/tx"
done
