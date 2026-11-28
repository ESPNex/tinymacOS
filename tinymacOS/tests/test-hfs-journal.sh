#!/bin/bash
# Current production parser, independent authored replay oracle; not authentic
# journal corpus, hardware, guest or complete APPLE-06 acceptance.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-hfs-journal-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
python3 tests/make-hfs-journal-fixtures.py "$D"
python3 tools/build-image-codecs.py "$D"
python3 - "$D" > "$D/sources-before.json" <<'PY'
from pathlib import Path
import hashlib,json,sys
p=Path(sys.argv[1]);print(json.dumps({s.name:hashlib.sha256(s.read_bytes()).hexdigest() for s in sorted(p.glob('*.img'))},indent=2))
PY
for opt in -O1 -O2;do
 flags=("$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch)
 gcc "${flags[@]}" tests/hfs_journal_host.c storage/apple_unicode.c storage/apple_compression.c crypto/sha256.c kernel/string.c -o "$D/journal-check"
 gcc "${flags[@]}" tests/apple_volumes_host.c storage/hfs.c storage/apfs.c storage/apple_compression.c storage/apple_unicode.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/volume-check"
 for file in "$D"/journal-*.img;do
  echo "CASE $opt $(basename "$file") oracle"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/journal-check" "$file" "${file%.img}.golden"
  echo "CASE $opt $(basename "$file") public namespace"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/volume-check" "$file" hfs
 done
 for file in "$D"/bad-*.img;do
  echo "CASE $opt $(basename "$file") refusal"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/journal-check" "$file" bad
 done
done
python3 - "$D" <<'PY'
from pathlib import Path
import hashlib,json,sys
p=Path(sys.argv[1]);before=json.loads((p/'sources-before.json').read_text());assert all(hashlib.sha256((p/n).read_bytes()).hexdigest()==v for n,v in before.items());print('PASS all journal source images SHA256 unchanged; no write callback invoked')
PY
