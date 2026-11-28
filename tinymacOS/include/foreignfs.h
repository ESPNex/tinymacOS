/* SPDX-License-Identifier: MIT
 * Read-only, bounded foreign-volume reader. No write callback exists.
 * Offsets/sizes in bytes, partition relative. Caller serializes the mount.
 */
#pragma once
#include "partition.h"
#define FV_NAME_BYTES 1021u /* 255 UTF-16 units, lossless worst-case UTF-8 */
/* Private RO-reader node, not the userspace Dirent ABI or an on-disk record.
 * An explicit NTFS :stream[:$DATA] selector travels with the node so later
 * positional reads cannot accidentally fall back to the unnamed DATA. */
typedef struct {u64 id,size,valid;u32 start,flags;int dir;char name[FV_NAME_BYTES],stream[FV_NAME_BYTES];} FvNode;
typedef struct {u64 vcn,lcn,length;int sparse;} FvRun;
typedef struct {
 void *context;u64 bytes;int (*read)(void*,u64,void*,size_t);
 int type;u32 bps,cluster,clusters,record,slots;u64 fat,heap,root,mft,mft_size;
 /* Retain encoded MFT mapping pairs, not a fixed 64-run expansion. */
 u8 runs[4096];unsigned nruns;void*mft_stream; /* private checked fragmented-MFT bootstrap */
 /* Private scratch owned by this mount; large MFT records do not consume the
  * syscall stack. Optional allocator also owns attribute-list/codec scratch. */
 void*(*alloc)(void*,size_t);void(*free)(void*,void*);
 u8 small_record[4096],*record_data,*large_runs;u64 fixed_root;u32 root_entries;
 /* Opt-in only after caller pins/freezes this entire source geometry.
  * Default readers remain uncached and observe metadata changes on each call. */
 int immutable_cache;unsigned fat_cached[2],fat_mru;u64 fat_cached_at[2];u8 fat_page[2][4096];
 u64 chain_id,chain_size,chain_index;u32 chain_start,chain_flags,chain_cluster,chain_slow,chain_fast;int chain_valid,chain_detect;
} ForeignFs;
int fv_mount(ForeignFs*,void*,u64,int(*)(void*,u64,void*,size_t));
int fv_root(ForeignFs*,FvNode*);
/* 1 entry, 0 EOF, -1 corrupt/unsupported/I/O. cookie starts at zero. */
int fv_next(ForeignFs*,const FvNode*,u64*,FvNode*);
int fv_lookup(ForeignFs*,const FvNode*,const char*,FvNode*);
i64 fv_read(ForeignFs*,const FvNode*,u64,void*,size_t);

/* Does not acquire a pin itself. Caller guarantees source immutability until
 * this ForeignFs is discarded or remounted; never enable on live RW views. */
void fv_immutable_cache(ForeignFs*);

/* Fresh or released object only. release after success OR failure. The legacy
 * allocation-free entry point retains support for records fitting its inline
 * scratch; retained image sources supply their own allocation domain. */
int fv_mount_alloc(ForeignFs*,void*,u64,int(*)(void*,u64,void*,size_t),void*(*)(void*,size_t),void(*)(void*,void*));
void fv_release(ForeignFs*);
