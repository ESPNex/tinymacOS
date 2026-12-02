#!/bin/bash
# Redistributable NPS HFS journal test volume; actual Mac-generated HFS+ read only.
set -euo pipefail
cd "$(dirname "$0")/.."
fixture=tests/fixtures/hfs-apfs/nps-2009-hfsjtest1-gen1.raw.img.gz
[[ $(sha256sum "$fixture" | cut -d' ' -f1) == 32af611aab60a266293c20a555de08d11e6371205ff5b6187600ecfb06b9cacc ]]
D=$(mktemp -d /var/tmp/tmc-hfs-real-corpus-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
mkdir "$D/extracted"
gzip -dc "$fixture" > "$D/image.raw"
[[ $(stat -c %s "$D/image.raw") == 10485760 ]]
[[ $(sha256sum "$D/image.raw" | cut -d' ' -f1) == beb7795dd6d1a5319f9c20101855ffff9665fcc11c6b23de822d50c0d1e388ee ]]
sha256sum "$D/image.raw" > "$D/before.sha256"
python3 tools/build-image-codecs.py "$D"
flags=(-O1 -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch)
gcc "${flags[@]}" tests/hfs_real_corpus_host.c storage/hfs.c storage/apple_unicode.c storage/apple_compression.c storage/image_codecs.c storage/image_checksums.c crypto/sha256.c kernel/string.c "$D/k-image-codecs.o" -o "$D/hfs-real-corpus"
ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/hfs-real-corpus" "$D/image.raw" "$D/extracted"
printf 'New file 1 contents - snarf\n' > "$D/file1.expected"
printf 'This is file 2 - snarf\n' > "$D/file2.expected"
cmp "$D/file1.expected" "$D/extracted/file1.txt"
cmp "$D/file2.expected" "$D/extracted/file2.txt"
# Match the independent DFXML MD5/SHA-1 for each file as an additional oracle.
[[ $(md5sum "$D/extracted/file1.txt" | cut -d' ' -f1) == fdb2cbe03eadd06158b0d3acd17d62aa ]]
[[ $(sha1sum "$D/extracted/file1.txt" | cut -d' ' -f1) == bc4eb9fa980cb82808292e47f023874b8e63d068 ]]
[[ $(md5sum "$D/extracted/file2.txt" | cut -d' ' -f1) == 476b30654f28faa9c46f5876c9d1ae5b ]]
[[ $(sha1sum "$D/extracted/file2.txt" | cut -d' ' -f1) == d1d2a3107039298f5e70c1699d36d1d37bf66b20 ]]
sha256sum --check "$D/before.sha256"
echo 'PASS NPS Digital Corpora HFS+ genuine macOS volume; read-only namespace/data and independent DFXML file hashes'
