#!/bin/bash
# Actual adapter + explicit raw-class/CPU/FS doubles; no physical USB claim.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-usb-executor-host-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
python3 tests/native_storage_source_contract.py
for opt in -O1 -O2;do
 gcc "$opt" -g -pthread -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/usb_executor_host.c kernel/string.c -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "$D/test"
done
