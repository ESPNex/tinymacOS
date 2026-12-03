#!/bin/bash
# Opt-in interoperability test: genuine unmodified Apple-distributed DMGs.
# Corpus and separately built codec object stay external; no font installation.
# Usage: bash tests/test-image8-real-apple.sh CORPUS CODECS_OBJECT 7ZIP_BINARY
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $# == 3 ]] || { echo "Usage: $0 CORPUS CODECS_OBJECT 7ZIP_BINARY" >&2; exit 2; }
corpus=$(realpath "$1");codecs=$(realpath "$2");seven=$(realpath "$3")
D=$(mktemp -d /var/tmp/tmc-real-apple-XXXXXXXX);trap 'rm -rf "$D"' EXIT
printf '%s  %s\n' 6d4a0b78e3aacd06f913f642cead1c7db4af34ed48856d7171a2e0b55d9a7945 "$corpus/SF-Mono.dmg" 1c2eedb4526cc0f326f8b7ea978f5a433756476a2c8c56072537608edb88f8f4 "$corpus/NY.dmg" | sha256sum -c -
"$seven" x -so "$corpus/SF-Mono.dmg" 'SFMonoFonts/SF Mono Fonts.pkg' > "$D/SF-Mono.reference"
"$seven" x -so "$corpus/NY.dmg" 'NYFonts/NY Fonts.pkg' > "$D/NY.reference"
[[ -s $D/SF-Mono.reference && -s $D/NY.reference ]]
for mode in ubsan-stack asan-memory;do
 flags=(-fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc -O1 -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie -Iinclude -Iarch "${flags[@]}" tests/image8_real_apple_host.c storage/image8.c storage/image_set.c storage/image_checksums.c storage/image_codecs.c storage/image_stream.c storage/iso9660.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/foreignfs.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c "${stack[@]}" "$codecs" -Wl,--gc-sections -o "$D/$mode"
 for name in SF-Mono NY;do
  path='/SF Mono Fonts.pkg';[[ $name != NY ]] || path='/NY Fonts.pkg'
  echo "CASE $mode $name"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode" "$corpus/$name.dmg" "$path" "$D/$name.reference"
 done
done
