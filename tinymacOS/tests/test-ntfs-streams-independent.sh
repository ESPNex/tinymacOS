#!/bin/bash
# Independent mkntfs/ntfscp/ntfscat reference; private reader + native RO namespace.
# Not a guest or physical-hardware acceptance test.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-ntfs-streams-independent-XXXXXXXX);trap 'rm -rf "$D"' EXIT
export LC_ALL=C.UTF-8
python3 - "$D" <<'PY'
from pathlib import Path
import sys
p=Path(sys.argv[1]);(p/'base').write_bytes(b'UNNAMED_ISOLATED\n');(p/'small').write_bytes(b'RESIDENT_ADS_EXACT\n');(p/'large').write_bytes(bytes((j*37+11)&255 for j in range(131101)))
PY
truncate -s 64M "$D/volume.ntfs"
mkntfs -F -Q "$D/volume.ntfs" > "$D/format.log" 2>&1
ntfscp "$D/volume.ntfs" "$D/base" /streams.bin
ntfscp -N note "$D/volume.ntfs" "$D/small" /streams.bin
ntfscp -N café "$D/volume.ntfs" "$D/large" /streams.bin
ntfscat -n note "$D/volume.ntfs" /streams.bin > "$D/small.reference"
ntfscat -n café "$D/volume.ntfs" /streams.bin > "$D/large.reference"
cmp "$D/small" "$D/small.reference";cmp "$D/large" "$D/large.reference"
sha256sum "$D/volume.ntfs" > "$D/before.sha256"
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude tests/ntfs_streams_independent_host.c storage/foreignfs.c kernel/string.c -o "$D/test"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/volume.ntfs" streams.bin "$D/base"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/volume.ntfs" streams.bin:note "$D/small.reference"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/test" "$D/volume.ntfs" 'streams.bin:café:$DATA' "$D/large.reference"
done
for mode in normal sanitized;do
 flags=();[[ $mode != sanitized ]] || flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
 python3 tools/build-ntfs.py "$D/$mode" ${flags:+--sanitize}
 gcc -O1 -g -fno-builtin -no-pie -ffunction-sections -fdata-sections -DTMC_NTFS_HOST -Iinclude "${flags[@]}" tests/ntfs_streams_namespace_host.c storage/ntfs_resize.c crypto/sha256.c kernel/string.c "$D/$mode/k-native-ntfs.o" -Wl,--gc-sections -o "$D/$mode-host"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/$mode-host" "$D/volume.ntfs" "$D/base" "$D/small.reference" "$D/large.reference"
done
sha256sum -c "$D/before.sha256"
echo 'PASS NTFS independent formatter/extractor and native namespace RO ADS; source unchanged; not Windows hardware or guest certification'
