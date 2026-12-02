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

`storage/apfs.c` currently exposes only `stat`, `list`, `read`, validation and seal inspection, and reports returned entries read-only. `fs/volumes.c` explicitly routes APFS data writes to failure. The new writer must preserve those defaults until the entire operation can commit safely. A non-NULL `ForeignIo.write` callback is necessary but not sufficient authorization; the caller must also pass filesystem, volume, snapshot and feature-policy checks.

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

No APFS writer code is present yet. The recent external APFS packaging candidate passed read-only container validation and six-volume enumeration, but it is an empty fixture with unresolved release-asset licensing and is not accepted as a redistributable test image. It may only be used as an external, expendable candidate after explicit authorization, and it does not provide APFS file-data or write/crash oracles. The included NPS corpus is HFS+ and cannot validate APFS writes.
