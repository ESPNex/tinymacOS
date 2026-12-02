# APFS write milestone — scope and safety gate

Status: APFS is selected as the first writer target. The current APFS backend is read-only; this document records the first requested operation set and blocks any claim of write support until the acceptance evidence below is complete.

## Requested operation set

Basic namespace CRUD for regular files and directories:

- create regular files and directories;
- write existing/new regular file data, including offset writes;
- truncate/extend regular files;
- rename/move entries;
- remove files and empty directories.

Initial safe profile is deliberately narrow: one ordinary, unencrypted, unsealed APFS volume in a single non-Fusion container, with no mounted system role, no snapshots, no clones/shared extents, no compression/resource-fork/xattr mutation, and no multi-volume-group relationship. Unsupported features must be refused before the first source write. The first tests must use expendable copies only. HFS+ and classic HFS remain separate future milestones; this does not choose their order after APFS.

## Existing integration boundary

The selected target is the APFS foreign-volume backend over the existing `ForeignIo` block-I/O adapter. TMCFS2 remains the native block filesystem and its on-disk format is not to be changed for this milestone. `storage/apfs.c` currently exposes only `stat`, `list`, `read`, validation and seal inspection, and reports returned entries read-only. `fs/volumes.c` explicitly routes APFS data writes to failure. The new writer must preserve those defaults until the entire operation can commit safely. A non-NULL `ForeignIo.write` callback is necessary but not sufficient authorization; the caller must also pass filesystem, volume, snapshot and feature-policy checks.

## Required on-disk transaction model

APFS is copy-on-write. An in-place data-block update is not acceptable because snapshots/clones or checkpoint references may retain the old block. The writer must create new data/metadata objects, update extent and catalog mappings and object maps, update allocation state, and publish a valid checkpoint in a defined write/flush order. Failure before the commit point must leave the prior checkpoint readable; after commit, the new namespace and data must be complete. If that cannot be proven for an operation, refuse it without writing.

## Acceptance before enabling writes

1. Host unit tests for B-tree key ordering/splits, object checksums, object-map generation selection, extent allocation/free-space accounting, reference safety and metadata rollback.
2. Generated fixture matrix for empty/full volumes, leaf/root splits, allocation exhaustion, Unicode/case behavior, long paths, offset writes, truncate both directions, rename collision, unlink and directory removal rules.
3. Fault injection at every block write and flush boundary. Each crash image must reopen to either the complete old state or complete new state, never a mixed tree; run the independent filesystem checker on each recovered image.
4. Independent readback: an independent APFS implementation and, when available on macOS, `fsck_apfs -n`/`diskutil` must verify the output and file bytes. A parser reading its own writer's output is not an independent oracle.
5. Source and destination copies are SHA-256 pinned. Tests verify original inputs unchanged, readback bytes match, and all unsupported encrypted/sealed/Fusion/snapshot/clone/system-role cases refuse before the first write.
6. Only after those gates pass may the volume namespace route APFS create/write/rename/remove operations to the writer. No write path is enabled by this scope document alone.

## Current status and blockers

An inspection-only `apfs_volume_write_preflight` allowlist now checks a single unsealed, non-Fusion, unencrypted, snapshot-free, ungrouped volume and walks catalog records to reject xattrs, unsupported inode/xfield types, hard links and sparse/shared/flagged extents. It requires write and flush callbacks to exist but never calls either. A generated clean profile fixture passes; encrypted, malformed and feature-rich generated fixtures refuse, with source hashes unchanged. The APFS metadata layer now has a checksummed variable/fixed-key B-tree node serializer and an in-memory staged transaction that orders file data, metadata, checkpoint data/map, then one validated NXSB publish block. Fault injection covers each write/flush boundary on disposable memory; pre-publish failures leave the previous checkpoint marker intact, while publish failures return an explicit uncertain result. The in-memory B-tree primitives support sorted insert/replace/remove in a leaf, resolve floor-fence root-to-leaf paths via a caller-supplied virtual/physical reference reader, and copy an already-resolved path bottom-up while updating parent fence keys and child references. The in-memory path editor now propagates a leaf split through each already-resolved ancestor, splits full internal nodes, and grows a new root when the old internal root overflows; it also updates root key/node counts and refuses underflow or invalid COW reservations. A physical fixed-key OMAP mapping-version editor now stages one `(OID, XID) -> physical block` record through that path editor and validates the resulting OMAP nodes; it does not yet publish a replacement OMAP object/root. APFS's pinned Unicode normalizer now computes the hashed directory-key CRC-32C, and catalog key construction/comparison handles hashed DREC names and file-extent offsets for future namespace plans. Checkpoint support now includes a conservative reader for the selected checkpoint's contiguous descriptor map chain and its ephemeral Space Manager mapping, CPM serialization/staging, NXSB checkpoint-field rebuilding and descriptor-copy/block-zero publication ordering in the transaction, plus bounded descriptor/data ring planning; fragmented checkpoint areas are rejected by this writer path. Sanitizer tests cover variable/fixed node encoding, leaf/internal/root splits, propagated path edits, OMAP mapping versions, Unicode-equivalent DREC hashes, checkpoint map serialization/ring bounds and Space Manager mapping validation. This remains a preparation layer, not a usable on-disk writer: spaceman bitmap mutation/allocation and publication, connecting planned OMAP B-tree roots to a complete container/volume OMAP update, safe full checkpoint allocation and ring reuse, inode/directory value updates, file extent/data COW and namespace operations are still outstanding. A checksummed physical OMAP-object COW builder now stages a planned physical OMAP B-tree mapping path, rewrites its nodes with physical-object headers, and points the replacement OMAP object at the new root. It still depends on caller-reserved blocks and is not yet wired to the NXSB publication or volume OMAP update path. Consequently the requested CRUD operations and independent `apfsck`/crash-image validation are not ready, and `fs/volumes.c` remains read-only for APFS.

The recent external APFS packaging candidate passed read-only container validation and six-volume enumeration, but it is an empty fixture with unresolved release-asset licensing and is not accepted as a redistributable test image. It may only be used as an external, expendable candidate after explicit authorization, and it does not provide APFS file-data or write/crash oracles. The included NPS corpus is HFS+ and cannot validate APFS writes.
