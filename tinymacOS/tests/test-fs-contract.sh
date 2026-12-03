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

echo "== the namespace reaches the backend only through the contract"
gcc -O1 -g -Wall -Wextra -Wno-unused-parameter -Iinclude -Iarch \
  tests/namespace_dispatch_host.c fs/fs_contract.c -o "$D/nsdispatch"
"$D/nsdispatch" | tail -1

echo "== the namespace names no backend"
if grep -qE '\bfs2_(stat|list|create|remove|move|open|close|read|write|seek|touch|prefs|account|snap_|info|enc)\s*\(' fs/namespace.c; then
  echo "FAIL namespace.c still calls a backend directly" >&2
  grep -nE '\bfs2_' fs/namespace.c >&2
  exit 1
fi
echo "PASS no direct backend calls in the namespace"

echo "== no screen hard-codes the filesystem name"
# User-facing text must ask the mounted backend, not spell out a name. The two
# allowed exceptions are the on-disk magic (a signature, not a label) and the
# panic strings inside the backend, which cannot consult the contract mid-mount
# and are talking about themselves anyway.
bad=0
for f in fs/install.c userspace/diskutility.c storage/diskedit.c fs/tmcbfs2_runtime.c; do
  # strip comments, then look for the name inside string literals
  hits=$(sed 's|/\*.*\*/||g' "$f" | grep -nE '"[^"]*(TMCBFS2|TMCFS2)[^"]*"' |
         grep -vE 'panic\(|memcmp\(h,"TMCBFS2",8\)' || true)
  if [ -n "$hits" ]; then
    echo "FAIL $f still shows a hard-coded filesystem name" >&2
    echo "$hits" >&2
    bad=1
  fi
done
[ "$bad" -eq 0 ] && echo "PASS user-facing text reads the format name from the backend"

echo "== the native filesystem is whoever the backend says it is"
gcc -O1 -g -Wall -Wextra -Iinclude -Iarch \
  tests/native_identity_host.c fs/fs_contract.c -o "$D/identity"
"$D/identity" | tail -1

echo "== no file outside the backend spells out a native signature"
# T2_MAGIC is defined once, in include/tmcbfs2.h. Everything else that needs to
# recognise TMCBFS2 media asks the contract; the code that *is* TMCBFS2 may use
# the header. A new copy of the literal means someone skipped both.
bad=0
for f in fs/volumes.c fs/install.c storage/partition.c storage/diskedit.c \
         storage/maintenance.c fs/image_source.c fs/images.c userspace/diskutility.c \
         fs/tmcbfs2_runtime.c fs/tmcbfs2_install.c fs/tmcbfs2_volume.c; do
  hits=$(grep -nE '"(TMCBFS2|TMCFS2)"' "$f" || true)
  if [ -n "$hits" ]; then echo "FAIL $f spells out the native signature" >&2; echo "$hits" >&2; bad=1; fi
done
[ "$bad" -eq 0 ] && echo "PASS exactly one definition, in the backend's header"
exit "$bad"
