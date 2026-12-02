#!/bin/bash
# External-only APFS candidate check. Does not download or redistribute payloads.
set -euo pipefail
cd "$(dirname "$0")/.."
[[ $# == 1 ]] || { echo "Usage: $0 EXTERNAL_ROOTFS_IMG" >&2; exit 2; }
image=$(realpath "$1")
case "$image" in /home/user/*) echo 'Keep the external candidate outside the persisted workspace.' >&2; exit 2;; esac
[[ -f "$image" && $(stat -c %s "$image") == 4294967296 ]]
expected=a7aebe8bcec1deecf9ff685053978202cee97c3ec4ed21737ad852316cad7c81
[[ $(sha256sum "$image" | cut -d' ' -f1) == "$expected" ]] || { echo 'Candidate SHA-256 mismatch' >&2; exit 1; }
D=$(mktemp -d /var/tmp/tmc-apfs-candidate-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
sha256sum "$image" > "$D/before.sha256"
python3 tools/build-image-codecs.py "$D"
flags=(-O1 -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch)
gcc "${flags[@]}" tests/apfs_external_candidate_host.c storage/hfs.c storage/apfs.c storage/apple_unicode.c storage/apple_compression.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/apfs-candidate"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/apfs-candidate" "$image"
sha256sum --check "$D/before.sha256"
echo 'PASS external APFS candidate was read-only; no payload downloaded or copied by this test'
