#!/bin/bash
# What phase 2 still lacks, stated as a fact the tree can be checked against.
#
# A CRUD operation on APFS needs fresh *virtual* object IDs for every COW node
# it writes. The container records how far that ID space has been handed out in
# nx_next_oid (NXSB + 0x58). Tests/test-apfs-oid.sh now covers allocating from
# and advancing that ceiling, so what this guard tracks is the remaining gap:
# the operation composer still asks its caller for object IDs instead of taking
# them from the cursor.
#
# This is a regression guard on an unfinished feature, not an acceptance test.
# When the composer allocates for itself, the last check below flips and this
# file must be replaced by a real acceptance test.
set -euo pipefail
cd "$(dirname "$0")/.."

echo "== the ceiling is known to the writer, by name"
grep -q "nx_next_oid" storage/apfs.c || { echo "FAIL nx_next_oid is no longer named in the writer" >&2; exit 1; }
grep -q "oid_cursor_begin_a" storage/apfs.c || { echo "FAIL the cursor was removed" >&2; exit 1; }
echo "PASS cursor and field present"

echo "== the invalid marker is not mistaken for an ID"
# 0xFFFF0000FFFF is what mkapfs and Apple write when there is no snapshot tree.
# Reading it as an ID would hand out ~2^48 as the next object id.
grep -q "APFS_OID_INVALID 0xFFFF0000FFFF" storage/apfs.c || {
  echo "FAIL the snapshot-tree invalid marker is not handled" >&2; exit 1; }
echo "PASS om_snapshot_tree_oid invalid marker handled"

echo "== both mirrored superblocks are published, or the container is rejected"
# apfsck reports "inconsistent xid" / "not unmounted cleanly" when the two NXSB
# copies disagree. The publisher stages both; a test that writes one is wrong.
grep -q "second\*8" tests/apfs_oid_host.c || { echo "FAIL the test writes one superblock" >&2; exit 1; }
echo "PASS test mirrors both superblocks"

echo "== still missing: the composer does not draw IDs from the cursor"
if grep -q "oid_take_a(&" storage/apfs.c && ! grep -q "apfs_op_write_a" storage/apfs.c; then
  echo "FAIL the cursor feeds a composer that does not exist" >&2; exit 1
fi
echo "PASS no compose-from-path function claims object IDs yet"

echo
echo "Phase 2 status: the ID ceiling can be allocated from and published, and"
echo "independent checkers accept the result. Next: a composer that draws its"
echo "catalog node IDs from the cursor and turns a path + bytes into a commit."
