/* SPDX-License-Identifier: MIT
 * Kernel-only partition view, shared by external writable filesystem drivers.
 * Coordinates are always 512-byte sectors; no partition-table I/O is exposed.
 * The caller holds fs_gate, validates the partition map and owns permissions.
 */
#pragma once
#include "base.h"
typedef struct {
 void*context;u64 sectors;u32 logical_bytes;
 int(*read)(void*,u64,u32,void*);
 int(*write)(void*,u64,u32,const void*); /* NULL = strictly read-only */
 int(*flush)(void*);
 void*(*alloc)(void*,size_t);void(*free)(void*,void*);
 u32(*timestamp)(void*); /* packed FAT timestamp from the real system clock */
} ForeignIo;
/* Full UTF8 name; the namespace adapter must NOT silently truncate to Dirent. */
typedef struct {u64 size;int dir,ro;char name[1021];} ForeignEntry;
enum { FOREIGN_OK=0,FOREIGN_IO=-1,FOREIGN_INVALID=-2,FOREIGN_READ_ONLY=-3,FOREIGN_EXISTS=-4,FOREIGN_MISSING=-5,FOREIGN_NOT_EMPTY=-6,FOREIGN_FULL=-7,FOREIGN_TOO_LARGE=-8 };
int fat_volume_stat(ForeignIo*,const char*,ForeignEntry*);
int fat_volume_list(ForeignIo*,const char*,ForeignEntry*,int,int);
int fat_volume_create(ForeignIo*,const char*,int);
int fat_volume_remove(ForeignIo*,const char*);
int fat_volume_move(ForeignIo*,const char*,const char*);
i64 fat_volume_read(ForeignIo*,const char*,u64,void*,size_t);
/* Positional write followed by truncate at offset+bytes, matching FS2 ABI.
 * In particular, a shorter overwrite never leaves an old tail visible. */
i64 fat_volume_write(ForeignIo*,const char*,u64,const void*,size_t);
/* Formats ONLY the supplied partition view as exFAT, no MBR/GPT or VHD.
 * Privileged caller must separately enforce consent, truly unallocated space,
 * source/extent disjointness and delayed partition-table publication. */
int fat_volume_format_exfat(ForeignIo*);

int nt_volume_stat(ForeignIo*,const char*,ForeignEntry*);
int nt_volume_list(ForeignIo*,const char*,ForeignEntry*,int,int);
int nt_volume_create(ForeignIo*,const char*,int);
int nt_volume_remove(ForeignIo*,const char*);
int nt_volume_move(ForeignIo*,const char*,const char*);
i64 nt_volume_read(ForeignIo*,const char*,u64,void*,size_t);
i64 nt_volume_write(ForeignIo*,const char*,u64,const void*,size_t);

int iso_volume_stat(ForeignIo*,const char*,ForeignEntry*);
int iso_volume_list(ForeignIo*,const char*,ForeignEntry*,int,int);
i64 iso_volume_read(ForeignIo*,const char*,u64,void*,size_t);

/* Apple catalogue/data-fork readers: never write to source media.
 * HFS+ committed internal journals are exposed through a read-only overlay. */
int hfs_volume_stat(ForeignIo*,const char*,ForeignEntry*);
int hfs_volume_list(ForeignIo*,const char*,ForeignEntry*,int,int);
i64 hfs_volume_read(ForeignIo*,const char*,u64,void*,size_t);

int apfs_volume_stat(ForeignIo*,const char*,ForeignEntry*);
int apfs_volume_list(ForeignIo*,const char*,ForeignEntry*,int,int);
i64 apfs_volume_read(ForeignIo*,const char*,u64,void*,size_t);

int apfs_volume_validate(ForeignIo*);
/* Non-mutating first-stage APFS write-profile audit. Zero means only that the
 * mounted volume passes the narrow structural allowlist; it does NOT enable
 * or authorize writes. A mutator must still validate its transaction, and
 * namespace dispatch stays read-only until the crash/independent-check gates
 * in docs/APFS-WRITE-SCOPE.md pass. */
int apfs_volume_write_preflight(ForeignIo*,const char*);

/* APFS namespace mutators. Present so call sites can be written and tested, and
 * so every one of them fails closed in exactly one place. They are NOT wired to
 * fs/volumes.c: docs/APFS-NATIVE-REPLACEMENT.md forbids that until the crash,
 * independent-checker and real-image gates in docs/APFS-WRITE-SCOPE.md pass.
 *
 * Each returns 0 on success and a negative value otherwise, matching the other
 * backends' shape. A successful call means the transaction committed; a refusal
 * means nothing on the medium changed. There is no partial state.
 *
 * Written against the on-disk format as apfsck and apfs/raw.h define it:
 *   APFS_TYPE_INODE=3, APFS_TYPE_FILE_EXTENT=8, APFS_TYPE_DIR_REC=9,
 *   APFS_TYPE_DSTREAM_ID=6; directory inodes carry nchildren and must keep it
 *   equal to their real child count, and hard links to directories are invalid.
 */
/* Positional write of an existing regular file, matching the FS2 ABI: the
 * result is truncated to offset+bytes, so a shorter overwrite never leaves an
 * old tail visible. The FS2 shape every other backend already implements. */
i64 apfs_volume_write(ForeignIo*,const char*,u64,const void*,size_t);
/* The timestamp variants take the caller's clock. The plain forms pass zero,
 * because this layer has no wall clock of its own and a fabricated mod_time
 * could never be corrected once written into an inode. */
i64 apfs_volume_write_at(ForeignIo*,const char*,u64,const void*,size_t,u64);
int apfs_volume_create_at(ForeignIo*,const char*,int,u64);
int apfs_volume_move_at(ForeignIo*,const char*,const char*,u64);
int apfs_volume_truncate_at(ForeignIo*,const char*,u64,u64);
/* Create a regular file (dir=0) or a directory (dir!=0) at an empty path.
 * Refuses if anything already exists there. */
int apfs_volume_create(ForeignIo*,const char*,int);
/* Remove a file or an EMPTY directory. A non-empty directory is refused, as is
 * anything with hard links left, because APFS has no unlink-while-open. */
int apfs_volume_remove(ForeignIo*,const char*);
/* Rename within one volume. APFS rename is a namespace operation only: the
 * inode, its stream and its extents keep their identity, so this never copies
 * data. Refuses across a volume boundary and onto an existing target. */
int apfs_volume_move(ForeignIo*,const char*,const char*);
/* Truncate or extend a regular file to an exact length. */
int apfs_volume_truncate(ForeignIo*,const char*,u64);

/* Offline SSV audit with a separately authenticated/pinned root digest.
 * The caller must retain IMMUTABLE main/tier2 sources and provision this anchor
 * through a trusted channel. Never copy the expected digest from this image.
 * Success verifies FS metadata and file-data hashes, not Apple Image4/boot policy.
 * Returns -3 for missing/mismatched anchor, -2 for nonsealed/nonroot scope.
 */
typedef struct {u8 volume_uuid[16],root_hash[64];u64 snapshot_xid;u32 hash_type,hash_size;} ApfsSealAnchor;
typedef struct {u64 hash_segments,data_bytes;int external_anchor_matched;} ApfsSealReport;
int apfs_volume_verify_seal(ForeignIo*,const char*,const ApfsSealAnchor*,ApfsSealReport*);

/* Unauthenticated identity extraction. Never use this alone to manufacture a
 * trusted external anchor; image4 adapter authenticates the entire source first. */
int apfs_volume_seal_identity(ForeignIo*,const char*,ApfsSealAnchor*);
int apfs_volume_verify_image4(ForeignIo*,const char*,const void*,size_t,const void*,size_t,u32,u64,u8*,size_t,ApfsSealReport*);
