# APFS fsck certification attempt — 2026-11-18

**Outcome: the authored fixture is NOT certifiable, and the writer preflight as written rejects every conformant APFS volume.** No image was modified.

## Apple `fsck_apfs` is not obtainable here

`fsck_apfs` ships only inside macOS (`/sbin/fsck_apfs`, part of Apple's closed-source diskdev command set). It has never been released as source and has no Linux build or package. This sandbox runs Linux (`6.1.189`, x86_64), so **Apple-grade certification could not be performed and is not claimed**. What follows uses the two independent open-source APFS implementations that do exist.

## Checkers used

| Tool | Provenance | Version / pin |
|---|---|---|
| `apfsck` | `linux-apfs/apfsprogs`, built from source | git `b9c4cb404f88ffab6c4f260bbab29a8fb4784907` (2026-11-12); also Debian `apfsprogs 0.2.0-1` cross-check, identical results |
| `fsapfsinfo` | Debian `libfsapfs-utils` (Joachim Metz) | `20240429-1+b1` |
| `apfs-dump` | `sgan81/apfs-fuse`, built from source | git `66b86bd525e8cb90f9012543be89b1f092b75cf3` |

None of these is Apple's checker. `apfsck`'s own manpage states it is experimental, reports but never repairs, and that Apple's tools should be used instead. A clean `apfsck` run is therefore *evidence of structural consistency*, not an Apple certification.

## Result matrix

| Image | Origin | `apfsck -cuw` | `fsapfsinfo` | `apfs-dump` | local preflight |
|---|---|---|---|---|---|
| `apfs_ci.partition.write-copy.img` | macOS-built (OTGMaster) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `apfs_cs.partition.write-copy.img` | macOS-built (OTGMaster) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `apfs-test-1.partition.write-copy.img` | macOS Sonoma (Sleuth Kit) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `mkapfs` `ref.img` (128 MiB) | independent Linux formatter | **PASS** (0) | **PASS** (0) | **PASS** (0) | **REJECT** `-3` |
| `apfs-write-profile.img` | this repo's own generator | **FAIL** (1) | **FAIL** (1) | segfault | **ACCEPT** (0) |

Hashes of the three macOS images are unchanged and match `APFS-ONLINE-WRITE-CANDIDATES.md` (`df90b40f…`, `0283ee68…`, `d480f309…`). `mkapfs` references: `ref.img` `4f7560ca989e9e3bbc2bbd103d942ea18fdbff3fc48e23044424bd6c1632cc94`, `ref_cs.img` `dbb71198588213c45703fb5df43ff8b9f061bbc75b54876feae9117555dce28e` (case-sensitive variant, also `apfsck` clean).

## Why the authored fixture fails certification

Two independent, unrelated defects; either alone is fatal.

1. **`fsapfsinfo`: `invalid object type: 0x00000001`.** The generator writes the container superblock with object type `1`, but APFS requires `0x80000001` for the NX superblock (the high bit marks an ephemeral object). `libfsapfs` refuses to open the container at all.
2. **`apfsck`: `Checkpoint superblock: out of range checkpoint data.`** The fixture declares `nx_xp_data_blocks = 0`. `apfsck` requires `data_index`/`data_next` to be inside a real checkpoint-data area, so a zero-length area is rejected. Real containers always have one.
3. Corroborating: `apfs-dump` segfaults after dumping the (malformed) NXSB.

An earlier note in this project claimed the fixture "passed a read-only parser oracle". That check used the project's **own** reader, so it was circular: it confirmed the generator and the reader agree with each other, not that the image is APFS-conformant. It is not.

## Correction to the earlier rejection diagnosis

The previous note in `APFS-ONLINE-WRITE-CANDIDATES.md` stated that the first rejected record (inode OID 2, xfield descriptor type 4) was *the* reason the macOS fixtures fail preflight. That is wrong in an important way: in `apfs_volume_write_preflight()` the geometry gate runs **before** `walk_all_a()`:

```c
if(volumes!=1||a.fusion||a.sealed||a.role||!zero_uuid_a(a.group)||a.snap_meta||a.extref||
   a.optional||(a.features!=1&&a.features!=8)||a.snapshot_catalog)return FOREIGN_READ_ONLY;
if(walk_all_a(&a,writable_record_a,NULL))return FOREIGN_READ_ONLY;
```

All three macOS images carry compatible features `0x2` (`APFS_FEATURE_HARDLINK_MAP_RECORDS`), so `a.optional != 0` and preflight returns at the geometry line; `a.snap_meta` and `a.extref` are likewise non-zero on every one of them. The record walk is never reached, so the xfield finding was real but never the operative gate. The diagnostic was calling `walk_all_a()` directly, which bypassed the geometry check.

## The substantive finding

The preflight profile is mis-specified, not the images. It requires `optional == 0`, `snap_meta == 0`, `extref == 0`, and an inode allowlist that admits only 40-byte xfield type 8 records. Under those conditions:

- Every macOS-formatted APFS volume is rejected, including ones that are independently `apfsck`-clean.
- A minimal, freshly formatted volume from an independent Linux formatter (`mkapfs`) is also rejected — it fails on the root inode's xfield type 4 (`APFS_INODE_NAME`, `'root'`).
- The only image that passes is one that is not a valid APFS container.

So the preflight cannot currently distinguish "unsupported geometry" from "corrupt image", and no conformant fixture can ever satisfy it.

## Required next steps

1. Fix `tests/make-apple-volume-fixtures.py`: emit NXSB object type `0x80000001`, allocate a real checkpoint-data area, and mirror `mkapfs`'s minimal tree layout.
2. Require the fixture to pass `apfsck -cuw` **and** `fsapfsinfo` in CI before the preflight test is allowed to claim a clean profile.
3. Re-specify the preflight: either accept the feature bits and trees that all real APFS v2 volumes carry (`optional` hardlink-map, nonzero `extref`/`snap_meta`), plus the standard inode xfields (`NAME`, `DREC`), or state explicitly that the writer targets a synthetic-only format and stop calling it an APFS write preflight.
4. Only after 1–3 may a real write be attempted on a disposable copy, with `apfsck` run before and after.

No APFS write has been performed, on any image, at any point in this work.
