#!/bin/bash
# Phase 1: the neutral filesystem contract.
#
# Proves the dispatch rules without a disk, and proves the kernel compiles the
# contract with its own flags. It does not mount anything.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-fs-contract-XXXXXXXX);trap 'rm -rf "$D"' EXIT

echo "== dispatch rules, with fake backends and no disk"
for opt in -O1 -O2; do
 gcc "$opt" -g -Wall -Wextra -Wno-unused-parameter -Iinclude -Iarch \
   tests/fs_contract_host.c fs/fs_contract.c -o "$D/contract"
 "$D/contract" | tail -1
done

echo "== the contract and both backends compile under the kernel's own flags"
K=(-O2 -ffreestanding -fno-stack-protector -fno-builtin -fno-asynchronous-unwind-tables
   -fno-unwind-tables -mno-red-zone -mgeneral-regs-only -fno-ident -Wall -Wextra
   -Wno-misleading-indentation -Wno-sign-compare -Iinclude -Iarch -fno-pie)
for f in fs/fs_contract.c fs/fs_tmcbfs2_backend.c fs/namespace.c; do
 gcc "${K[@]}" -c "$f" -o "$D/$(basename "$f").o"
 echo "PASS kernel-compile $f"
done

echo "== the namespace constants still mean what the call sites assume"
grep -q 'FS_CTL_NOENT == -2' include/fs_contract.h && echo "PASS fallback is -2"
grep -q 'FS_CTL_UNSUPPORTED == -3' include/fs_contract.h && echo "PASS refusal is -3"

echo "PASS neutral filesystem contract"
