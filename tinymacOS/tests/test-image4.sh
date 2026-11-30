#!/bin/bash
# Genuine offline Image4 chain/role/policy/payload + runtime/APFS audit.
# Corpus is external and mandatory: absence is a failure, never a skipped PASS.
set -euo pipefail
cd "$(dirname "$0")/.."
CORPUS=$(realpath "${TMC_IMAGE4_CORPUS:?Set TMC_IMAGE4_CORPUS to the pinned external corpus}")
D=$(realpath -m "${TMC_IMAGE4_WORK:-$(mktemp -d /var/tmp/tmc-image4-XXXXXXXX)}")
case "$CORPUS/ $D/" in *'/home/user/'*) echo 'Keep Apple corpus and generated artifacts outside the workspace.' >&2;exit 2;;esac
mkdir -p "$D";if [[ -z ${TMC_IMAGE4_WORK:-} ]];then trap 'rm -rf "$D"' EXIT;fi
python3 tools/check-image4-vendor.py
python3 - "$CORPUS" <<'PY'
from pathlib import Path
import hashlib,sys
c=Path(sys.argv[1]);pins={'ticket.im4m':'5d664050cd6b5d4e2452f5ca73f8dee44e299e5386ce839b7f5d5973bc75d778','096-63034-082.dmg':'d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe','096-63034-082.dmg.root_hash':'80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343','apple-extra-content-root.der':'90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7'}
for name,pin in pins.items():assert hashlib.sha256((c/name).read_bytes()).hexdigest()==pin,name
print('PASS pinned independent Apple source/corpus identities')
PY
INC=(-Iinclude -Iarch -Ivendor/image4-oc-1.0.8)
CRYPTO=(crypto/image4.c crypto/sha384.c crypto/rsa_verify.c kernel/string.c)
for opt in -O1 -O2;do
 common=("$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer "${INC[@]}")
 gcc "${common[@]}" tests/image4_host.c "${CRYPTO[@]}" -o "$D/parser"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/parser" "$CORPUS/ticket.im4m" "$CORPUS/096-63034-082.dmg.root_hash"
 gcc "${common[@]}" tests/image4_role_host.c crypto/{sha384,rsa_verify}.c kernel/string.c -o "$D/role"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/role" "$CORPUS/ticket.im4m"
 gcc "$opt" -fno-builtin -fPIC -shared "${INC[@]}" "${CRYPTO[@]}" -o "$D/math.so"
 python3 tests/image4_crypto_differential.py "$D/math.so" "$CORPUS" > "$D/math-${opt#-}.json"
 cat "$D/math-${opt#-}.json"
done
python3 tools/build-image-codecs.py "$D"
for opt in -O1 -O2;do for mode in ubsan-stack asan-memory;do
 flags=("$opt" -g -fno-builtin -ffunction-sections -fdata-sections -fno-pie -no-pie "${INC[@]}" -fsanitize=undefined -fno-omit-frame-pointer);stack=(arch/image_stack.S)
 if [[ $mode == asan-memory ]];then flags+=(-fsanitize=address -DIMAGE8_HOST_ASAN);stack=();fi
 gcc "${flags[@]}" tests/image4_runtime_host.c storage/{image4_seal,image8,image_set,image_checksums,image_codecs,image_stream,iso9660,hfs,apfs,apple_unicode,apple_compression,foreignfs,tmcbfs2,partition,maintenance}.c crypto/{image4,sha384,rsa_verify,sha256}.c kernel/string.c "${stack[@]}" "$D/k-image-codecs.o" -Wl,--gc-sections -o "$D/runtime-${opt#-}-$mode"
 ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/runtime-${opt#-}-$mode" "$CORPUS/096-63034-082.dmg" "$CORPUS/ticket.im4m" "$CORPUS/096-63034-082.dmg.root_hash"
done;done
