#!/bin/bash
# Component development: authored HFS+ resources, not full Apple-07/corpus.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-hfs-alias-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
python3 tests/make-hfs-alias-fixtures.py "$D"
if [[ -n ${TMC_ALIAS_REFERENCE_DIRECTORY:-} ]];then
 PYTHONPATH="$TMC_ALIAS_REFERENCE_DIRECTORY" python3 - "$D" <<'PY'
from pathlib import Path
import sys
from mac_alias import Alias
from importlib.metadata import version
assert version('mac_alias')=='2.2.3'
p=Path(sys.argv[1]);ids=[11,13,30,34,33,999,15,11]
for name,id in zip(['alias-file','alias-folder','alias-chain','alias-cycle-a','alias-cycle-b','alias-dangling','alias-symlink','alias-unicode'],ids):
 a=Alias.from_bytes((p/(name+'.alias')).read_bytes());assert a.target.cnid==id and a.volume.fs_type==b'H+';print('PASS independent mac_alias2.2.3 decoded',name,'CNID',id)
PY
else echo 'NOT RUN independent mac_alias reference: set TMC_ALIAS_REFERENCE_DIRECTORY; no independent-corpus claim';fi
python3 - "$D" > "$D/before.json" <<'PY'
from pathlib import Path
import hashlib,json,sys
p=Path(sys.argv[1]);print(json.dumps({s.name:hashlib.sha256(s.read_bytes()).hexdigest() for s in p.glob('*.img')}))
PY
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/hfs_alias_host.c storage/hfs.c storage/apple_unicode.c storage/apple_compression.c kernel/string.c -o "$D/check"
 echo "CASE $opt aliases"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check" "$D/aliases.img" good
 for file in "$D"/bad-*.img;do
  echo "CASE $opt $(basename "$file")"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check" "$file" bad
 done
done
python3 - "$D" <<'PY'
from pathlib import Path
import hashlib,json,sys
p=Path(sys.argv[1]);before=json.loads((p/'before.json').read_text());assert all(hashlib.sha256((p/n).read_bytes()).hexdigest()==v for n,v in before.items());print('PASS all alias source images SHA256 unchanged; no writes')
PY
