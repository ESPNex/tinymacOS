# APFS fsck certification attempt — 2026-11-18

**Outcome (revised after the four remediation steps): the authored fixture is now a structurally valid APFS v2 container accepted by `apfsck -cuw`, `fsapfsinfo` and `apfs-fuse`; the preflight was re-specified and accepts it; and one real metadata transaction has been committed to a throwaway copy and re-verified. Apple `fsck_apfs` certification remains impossible on Linux and is not claimed.** The original findings, which motivated the remediation, are preserved below.

## Apple `fsck_apfs` is not obtainable here

`fsck_apfs` ships only inside macOS (`/sbin/fsck_apfs`, part of Apple's closed-source diskdev command set). It has never been released as source and has no Linux build or package. This sandbox runs Linux (`6.1.189`, x86_64), so **Apple-grade certification could not be performed and is not claimed**. What follows uses the two independent open-source APFS implementations that do exist.

## Checkers used

| Tool | Provenance | Version / pin |
|---|---|---|
| `apfsck` | `linux-apfs/apfsprogs`, built from source | git `b9c4cb404f88ffab6c4f260bbab29a8fb4784907` (2026-11-12); also Debian `apfsprogs 0.2.0-1` cross-check, identical results |
| `fsapfsinfo` | Debian `libfsapfs-utils` (Joachim Metz) | `20240429-1+b1` |
| `apfs-dump` | `sgan81/apfs-fuse`, built from source | git `66b86bd525e8cb90f9012543be89b1f092b75cf3` (aborts on containers with no second device, identical on `mkapfs` output, so not a fixture signal) |
| `apfs-fuse` / `apfsutil` | same tree, built with `libfuse-dev` | used here to mount the volume read-only and list it |

None of these is Apple's checker. `apfsck`'s own manpage states it is experimental, reports but never repairs, and that Apple's tools should be used instead. A clean `apfsck` run is therefore *evidence of structural consistency*, not an Apple certification.

## Result matrix

Current state, after the four point-4 steps were carried out:

| Image | Origin | `apfsck -cuw` | `fsapfsinfo` | `apfs-fuse` | local preflight |
|---|---|---|---|---|---|
| `apfs_ci.partition.write-copy.img` | macOS-built (OTGMaster) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `apfs_cs.partition.write-copy.img` | macOS-built (OTGMaster) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `apfs-test-1.partition.write-copy.img` | macOS Sonoma (Sleuth Kit) | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `mkapfs` `ref.img` (128 MiB) | independent Linux formatter | **PASS** (0) | **PASS** (0) | not run | **REJECT** `-3` |
| `apfs-write-profile.img` (regenerated) | `tests/make-apfs-write-fixture.py` | **PASS** (0) | **PASS** (0) | **PASS** (mounts, lists `root`/`private-dir`) | **ACCEPT** (0) |
| same, after one real metadata transaction | this repo's transaction machine | **PASS** (0) | **PASS** (0) | **PASS** (mounts) | **ACCEPT** (0) |
| `apfs-write-profile.img` (previous synthetic build) | old `make_apfs(profile=True)` | **FAIL** (1) | **FAIL** (1) | not run | ACCEPT (by accident) |

Hashes of the three macOS images are unchanged and match `APFS-ONLINE-WRITE-CANDIDATES.md` (`df90b40f…`, `0283ee68…`, `d480f309…`). `mkapfs` references: `ref.img` `4f7560ca989e9e3bbc2bbd103d942ea18fdbff3fc48e23044424bd6c1632cc94`, `ref_cs.img` `dbb71198588213c45703fb5df43ff8b9f061bbc75b54876feae9117555dce28e` (case-sensitive variant, also `apfsck` clean).

## What changed, and why

The old authored fixture failed certification on two independent, unrelated defects; either alone was fatal:

1. **`fsapfsinfo`: `invalid object type: 0x00000001`.** The generator wrote the container superblock with object type `1`, but APFS requires `0x80000001` (the high bit marks an ephemeral object). `libfsapfs` refused to open the container at all.
2. **`apfsck`: `Checkpoint superblock: out of range checkpoint data.`** The fixture declared `nx_xp_data_blocks = 0`. `apfsck` requires `data_index`/`data_next` to sit inside a real checkpoint-data area, so a zero-length area was rejected. Real containers always have one.
3. Corroborating: `apfs-dump` segfaulted after dumping the malformed NXSB.

The previous fixture had been declared "clean" by a check that used the project's **own** reader. That was circular: it confirmed the generator and the reader agreed with each other, not that the image was APFS-conformant. It was not.

`tests/make-apfs-write-fixture.py` now reimplements the layout `mkapfs` itself produces for an 8 MiB container — the same checkpoint geometry, the same internal-pool placement (bitmap ring at `CPOINT_END+10`, pool at `0x57`), the same minimal catalog. The single source of truth for every offset was `mkapfs`'s own output, diffed block by block against `apfsck`'s independently recomputed allocation bitmap. `tests/make-apple-volume-fixtures.py` now delegates the `apfs-write-profile.img` build to it.

## Preflight re-specification

The preflight profile was mis-specified, not the images. It demanded `optional == 0`, `snap_meta == 0`, `extref == 0`, `internal_flags == 0`, and an inode allowlist that admitted only 40-byte xfield type 8 (`DSTREAM`) records. Under those conditions:

- Every macOS-formatted APFS volume was rejected, including ones independently `apfsck`-clean.
- A minimal freshly formatted volume from `mkapfs` was rejected too: compatible feature `0x2` (`APFS_FEATURE_HARDLINK_MAP_RECORDS`) is on every real volume, and the root inode's `NAME` xfield (type 4) was outside the allowlist.
- The only image that passed was one that was not a valid APFS container.

`apfs_volume_write_preflight()` was re-specified along the first branch of the choice the task allowed — accept what every real APFS v2 volume carries, nothing more:

| Gate | Before | After |
|---|---|---|
| compatible features | `a.optional == 0` | `a.features & ~0x2 == 0` (hardlink-map only) |
| `extref` / `snap_meta` | required zero | no longer required zero: every formatter points these at present-but-empty trees |
| inode `internal_flags` | required zero | `& ~(NO_RSRC_FORK \| MAINTAIN_DIR_STATS) == 0`, the two bits `mkapfs` always sets |
| inode xfields | `DSTREAM` only | `DSTREAM` + the standard `NAME` (type 4, flags `DO_NOT_COPY`), each at most once, every other type still fail-closed |
| dentry keys | hashed or unhashed | unchanged (both already accepted) |

The xfield values were also being decoded at the wrong base: `at` is an offset into the xfield blob at `value+92`, not into the value start. That bug is fixed. Everything else — one volume, no Fusion, unsealed, no role, zero group UUID, no snapshot catalog, unknown record kinds rejected — is unchanged and still fails closed.

`tests/check-apfs-write-profile.sh` is the independent gate that step 2 required. `tests/test-apfs-write-preflight.sh` calls it before it compiles the local reader, so the test can no longer report a clean profile on an image no third-party checker accepts. A missing checker is a hard failure, never a skip.

## The real write

`tests/test-apfs-real-write.sh` generates a fixture in a temporary directory, verifies it with both independent checkers, then runs `tests/apfs_write_real_host.c`. That driver opens the image `O_RDWR` and commits one genuine metadata transaction through the production transaction machine in `storage/apfs.c`: new XID, every ephemeral object relocated into the next checkpoint-data slots, new checkpoint map chain, new container superblock, `fsync`ed in the production phase order.

Result on the first attempt: the write committed and `fsapfsinfo`/`apfs-fuse` still read the volume, but `apfsck` reported `Container superblock: next transaction id is wrong.` `checkpoint_superblock_build_a()` was advancing `nx_xid` without advancing `nx_next_xid` (`0x60`). That is a real defect the real-write test found and no unit test had: the transactional tests exercise ordering and failure injection, not the on-disk superblock field. It is fixed, and the suite now covers it.

After the fix, on a fresh copy:

```
before   apfsck -cuw = 0, fsapfsinfo = 0, sha256 b17f153e…
write    xid 1 -> 2, desc_next 2 -> 4, data_next 4 -> 8, 7 blocks, 6 reserved
after    apfsck -cuw = 0, fsapfsinfo = 0, apfs-fuse mounts, preflight = 0
         sha256 c65c4289… (image genuinely changed)
```

All of this runs on a throwaway file in `/var/tmp` that is deleted on exit. No real container, partition, or disk is touched, and the preflight still refuses to dispatch any CRUD operation: `apfs_volume_write_preflight()` remains an inspection-only gate.

## Container creation (`storage/apfs_format.c`)

`apfs_format_volume()` builds a container from nothing. It does not invent a
layout: it reproduces, field for field, the geometry `tests/make-apfs-write-
fixture.py` emits, which is mkapfs's layout and is itself certified. The two
images are byte-identical apart from block 63 — the volume superblock, which
carries the label, the volume UUID and the formatter identity.

Writing it in C surfaced six defects that the Python generator had already been
fixed for, which is the point of having two independent implementations of the
same specification:

| Symptom apfsck reported | Real cause |
|---|---|
| `Inode record: value size incompatible with xfields.` | The xfield descriptor table was never written; the reader was parsing payload bytes as descriptors. |
| same | `xf_used_data` must equal everything past the descriptor table (aligned payload total), not the sum of unaligned descriptor sizes. |
| same | The value omitted the 8 bytes of descriptor table from its own length, so the table overwrote the first payload. |
| `Inode xfield: wrong size` | NAME's `x_size` must be the real length including NUL; the padding belongs in `xf_used_data` only. |
| `Data stream: missing reference count.` | A DSTREAM xfield with no physical extent behind it is rejected: apfsck builds the dstream table from extent records. An empty file carries NAME alone. |
| `Spaceman: offset is not aligned to 8 bytes.` / `Internal pool: used bitmap marked as free.` | `sm_dev[0].sm_addr_offset` must point at the CIB array (inside the structure, 0x180), and the bitmap-copy chain must start with an invalid entry at index 0. |

None of these could be found by self-consistency: the in-tree reader accepted
every one of those images except the last, and the last only because the
preflight walks records strictly. They were found by handing the output to a
checker written by someone else.

`tests/test-apfs-format.sh` formats an image, runs `apfsck` in three modes and
`fsapfsinfo`, asserts the in-tree preflight accepts its own output, and asserts
that only block 63 differs from the certified reference. `tests/apfs_format_
refusals.c` covers the negative side: no write callback, wrong logical block
size, a device too small, or a missing allocator are all refusals, and nothing
is written before the first successful check.

The formatter is deliberately narrow: one 8 MiB container, one unencrypted
volume, empty. It is a foundation, not a `newfs_apfs`. It does not create
snapshots, encrypt, or add volumes to an existing container.

## What this is not

`apfsck` is not Apple's checker and neither is `libfsapfs`. Apple's `fsck_apfs` is closed source and unavailable on Linux, so no run here certifies the image against Apple's implementation. A green `apfsck -cuw`, a green `fsapfsinfo`, a mounted `apfs-fuse` volume and a self-consistent transaction are evidence of structural consistency by four independent readers, three of which were not written for this fixture. That is the strongest claim the available tooling supports.
