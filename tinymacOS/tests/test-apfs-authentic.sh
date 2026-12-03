#!/bin/bash
# Real historical macOS-generated APFS, NOT an authentic sealed/Fusion corpus.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $# -ge 3 ]] || { echo "Usage: $0 CORPUS CODECS_OBJECT SEVEN [EXTERNAL_OUTPUT]" >&2;exit 2; }
corpus=$(realpath "$1");codecs=$(realpath "$2");seven=$(realpath "$3")
D=${4:-$(mktemp -d /var/tmp/tmc-authentic-apfs-XXXXXXXX)}
case "$D/" in /home/user/*) exit 2;;esac
mkdir -p "$D"
if [[ $# -lt 4 ]];then trap 'rm -rf "$D"' EXIT;fi
for mode in ubsan-stack asan-memory;do
 flags=(-fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc -O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -Iinclude -Iarch "${flags[@]}" tests/image8_real_apfs_host.c storage/image8.c storage/image_set.c storage/image_checksums.c storage/image_codecs.c storage/image_stream.c storage/iso9660.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/foreignfs.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c "${stack[@]}" "$codecs" -Wl,--gc-sections -o "$D/$mode"
done
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 python3 tests/run-authentic-apfs-corpus.py "$corpus" "$D" "$seven" "$D/ubsan-stack" "$D/asan-memory"
