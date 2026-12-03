#!/bin/bash
# No physical block device or user-owned disk is opened by this test.
set -euo pipefail
cd "$(dirname "$0")/.."
: "${TMC_BUILD:?External build directory required}"
out=$(mktemp -d /var/tmp/tmc-partition-test-XXXXXXXX)
trap 'rm -rf "$out"' EXIT
python3 tools/bios-image.py "$TMC_BUILD"
C=(-O1 -g -ffunction-sections -fdata-sections -fno-builtin -Iinclude -Iarch
 -DTMC_MBR_PATH=\""$TMC_BUILD/bios-mbr.bin"\" -DTMC_COEXIST_PATH=\""$TMC_BUILD/bios-coexist.bin"\")
S=(tests/fs2_install_host.c fs/tmcbfs2_volume.c storage/fs2_convert.c crypto/vault2.c crypto/pbkdf.c crypto/monocypher/monocypher.c storage/tmcbfs2_seed.c storage/tmcbfs2.c tests/fs_names_host_alloc.c storage/fs_names.c storage/apple_unicode.c storage/partition.c fs/fs_contract.c storage/maintenance.c crypto/sha256.c kernel/string.c arch/biosdisk.S)
gcc "${C[@]}" "${S[@]}" -Wl,--gc-sections -o "$out/test"
"$out/test"
gcc "${C[@]}" -fsanitize=address,undefined -fno-omit-frame-pointer "${S[@]}" -Wl,--gc-sections -o "$out/sanitized"
ASAN_OPTIONS=detect_leaks=1 "$out/sanitized"
