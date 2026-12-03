# APFS online write candidates — 2026-11-18

Downloaded public fixtures for inspection only; none has been written. The disposable candidates are under `/var/tmp/apfs-real-write-candidate/`.

## OTGMaster macOS-built E2E archive

Source: `moylali/OTGMaster` APFS fixture PR and its `testdata/apfs/PROVENANCE.md` ([PR](https://github.com/moylali/OTGMaster/pull/24), [provenance](https://raw.githubusercontent.com/moylali/OTGMaster/main/testdata/apfs/PROVENANCE.md)). The archive hash matches the published SHA-256, and the two plain test images match the published per-image hashes.

- Archive: `/var/tmp/apfs-real-write-candidate/apfs-images.tar.xz`
- Archive SHA-256: `097eca6f8b1e80b2e5e9d8ff246e6dec08a19bc3dd2ccfb4c9436a415d4ffd9b`
- Whole-disk `apfs_ci` disposable copy: `/var/tmp/apfs-real-write-candidate/apfs_ci.write-copy.img`, SHA-256 `787a7b7e619523c6e767831e46db19c666a3560493deea4af3075f6ccc413541`
- Whole-disk `apfs_cs` disposable copy: `/var/tmp/apfs-real-write-candidate/apfs_cs.write-copy.img`, SHA-256 `99ba8d358fb5ccd6ea50cd77e431b6714f505ccc8bb686ebff6709e1b3059e9e`
- APFS partition slices were extracted from GPT partition sectors 40–131031. `fsapfsinfo 20240429` recognized each as one `OTGAPFS` volume.
- `apfs_ci.partition.write-copy.img` SHA-256 `df90b40fea7a181468753766604d9fe8cf1073153f95a56a199605a43e08f688`; preflight returned `FOREIGN_READ_ONLY` (`-3`), write callbacks 0, flush callbacks 0.
- `apfs_cs.partition.write-copy.img` SHA-256 `0283ee6808858624d2645b9c3828d716db35e180f9c5995c1817d09d685bd955`; preflight returned `FOREIGN_READ_ONLY` (`-3`), write callbacks 0, flush callbacks 0.

## Sleuth Kit issue attachment

Source: the public `apfs-test-1.zip` attached to Sleuth Kit issue #3032 ([issue](https://github.com/sleuthkit/sleuthkit/issues/3032)). The zip hash is `328bc3778d5540da96c102da63c662dbaaaa764a794ec46b1d2ff2b743d014c5`. Its APFS partition begins at sector 40; the extracted disposable partition slice is `/var/tmp/apfs-real-write-candidate/apfs-test-1.partition.write-copy.img`, SHA-256 `d480f3092ff3c2d3fa06dd27496a06743618bcfde098381146a49ce4cdc25492`. `fsapfsinfo 20240429` recognized one `apfs-test-1` volume. Writer preflight returned `FOREIGN_READ_ONLY` (`-3`) with zero write/flush callbacks.

## Decision

All three downloaded APFS partition copies fail preflight and remain byte-for-byte unchanged. None is an eligible write target; do not bypass the gate or enable the general write dispatch for these images. A candidate that passes preflight is still required before attempting a real commit/recovery run.

## Exact preflight rejection identified

A diagnostic build (read-only callbacks; no write/flush invoked) walked each fixture and found its first rejected record at inode OID 2, record type 3 (root directory). The inode has one xfield: descriptor type 4, payload size 5 (first payload byte `0x72`, `r`). The current `writable_record_a()` allowlist rejects this xfield because it only accepts xfield descriptor type 8 with a 40-byte payload; the record fails the `d[0] != 8 || size != 40` guard. This is a real record-level defect, but it is **not** the operative reason these fixtures are rejected—see the correction in `APFS-FSCK-CERTIFICATION.md`: the volume-geometry gate returns first, because every macOS volume has `optional = 0x2`, nonzero `extref` and nonzero `snap_meta`. The previously noted case-insensitive profile for `apfs-test-1` is not needed to explain this rejection and is not established as the cause. Other container/volume constraints may also reject different images independently.

The diagnostic reported, for all three images, `write_callbacks=0` and `flush_callbacks=0`; no writes have been performed. The allowlist is intentionally fail-closed, so this finding does not authorize bypassing it or writing these fixtures.

## Authored fixture that passes preflight

The preflight was re-specified to admit what every real APFS v2 volume carries
(hardlink-map compatible feature, present-but-empty extent-reference and
snapshot-metadata trees, the standard `NAME` inode xfield, `NO_RSRC_FORK`
internal flag) instead of demanding their absence. See
`APFS-FSCK-CERTIFICATION.md` for the full table of gates.

The profile fixture was rebuilt to match the layout `mkapfs` produces, so it is
now accepted by independent checkers as well as by the preflight:

- Generator: `tests/make-apfs-write-fixture.py`, called from
  `tests/make-apple-volume-fixtures.py` for the `apfs-write-profile.img` name.
- Size: 8,388,608 bytes (8 MiB); volume name `Test APFS`.
- `apfsck -cuw` exit 0, `fsapfsinfo` exit 0, `apfs-fuse` mounts and lists
  `root` and `private-dir`.
- `apfs_volume_write_preflight()` returns `FOREIGN_OK`; spy callbacks record
  zero writes and zero flushes.
- Guarded by `tests/check-apfs-write-profile.sh`, which
  `tests/test-apfs-write-preflight.sh` runs before it may report a clean
  profile.

This is still an **authored structural fixture**, not a macOS-formatted image
and not `fsck_apfs`-certified. Passing three independent readers establishes
structural consistency; it does not establish interoperability with Apple's
implementation, and it is not by itself authorization to write to a user's
volume.

## Real write on a disposable copy

`tests/test-apfs-real-write.sh` performs one genuine metadata transaction on a
throwaway copy and re-runs both checkers afterwards. It committed successfully
and found a real defect — `nx_next_xid` was not advanced when the container
superblock was rebuilt — which is now fixed. The preflight remains
inspection-only: no CRUD dispatch is enabled, and nothing in the test suite
writes to anything but a temporary file it created.
