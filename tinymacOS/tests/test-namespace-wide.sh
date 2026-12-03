#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-namespace-wide-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -ffunction-sections -fdata-sections -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch -Iuserspace tests/namespace_wide_host.c fs/volumes.c fs/fs_contract.c kernel/string.c -Wl,--gc-sections -o "$D/check"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check"
 gcc "$opt" -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -fsanitize=address,undefined -Iinclude -Iarch tests/kext_wide_stack_host.c kernel/string.c -Wl,--gc-sections -o "$D/kext"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/kext"
done
