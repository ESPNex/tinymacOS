#!/bin/bash
# APFS filename semantics, and the TMCBFS2 core applying them.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-fs-names-XXXXXXXX);trap 'rm -rf "$D"' EXIT

echo "== the rules themselves"
gcc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch \
  tests/fs_names_host.c storage/fs_names.c tests/fs_names_host_alloc.c \
  storage/apple_unicode.c kernel/string.c -o "$D/rules"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 "$D/rules"

echo "== the TMCBFS2 core actually behaves this way"
gcc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude \
  tests/tmcbfs2_names_host.c tests/fs_names_host_alloc.c storage/tmcbfs2.c \
  storage/fs_names.c storage/apple_unicode.c kernel/string.c -o "$D/core"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 "$D/core"

echo "PASS APFS filename semantics"
