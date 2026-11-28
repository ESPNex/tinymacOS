#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-fsgate-XXXXXXXX);trap 'rm -rf "$D"' EXIT
for mode in normal sanitized;do
 flags=();[[ $mode != sanitized ]] || flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
 for name in fs_gate_host fs_gate_unwind_host;do
  gcc -O1 -g -pthread -fno-builtin -fno-pie -no-pie -ffunction-sections -fdata-sections -Iinclude -Iarch "${flags[@]}" "tests/$name.c" kernel/string.c -Wl,--gc-sections -o "$D/$name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$name"
 done
done
