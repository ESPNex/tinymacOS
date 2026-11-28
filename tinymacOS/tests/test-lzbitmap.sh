#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-lzbitmap-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
# Optional existing corpus directory avoids network; every file is verified.
python3 - "$D" "${1:-}" <<'PY'
from pathlib import Path
import hashlib,json,shutil,sys,urllib.request
out=Path(sys.argv[1]);existing=Path(sys.argv[2]) if sys.argv[2] else None
lock=json.loads(Path('tests/fixtures/lzbitmap-corpus.json').read_text())
for name,row in lock['files'].items():
    data=(existing/name).read_bytes() if existing else urllib.request.urlopen(lock['upstream']+name,timeout=60).read()
    assert len(data)==row['size'] and hashlib.sha256(data).hexdigest()==row['sha256'],name
    (out/name).write_bytes(data)
PY
python3 tools/build-image-codecs.py "$D" --sanitize
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/lzbitmap_host.c storage/image_codecs.c storage/image_checksums.c kernel/string.c "$D/k-image-codecs.o" -o "$D/run"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 "$D/run" "$D"
done
