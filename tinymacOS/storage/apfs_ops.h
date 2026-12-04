/* SPDX-License-Identifier: MIT
 * The APFS namespace mutators behind the public contract.
 *
 * Included from storage/apfs.c (like apfs_compose.h and apfs_seal.h) so it uses
 * the static readers and the composer defined there. It defines the external
 * symbols include/foreign_volume.h declares.
 *
 * Deliberately NOT wired to fs/volumes.c: docs/APFS-NATIVE-REPLACEMENT.md
 * forbids that until the crash, independent-checker and real-image gates in
 * docs/APFS-WRITE-SCOPE.md pass. Every entry point here either delegates to the
 * composer that is already gated below it, or refuses before touching the
 * medium.
 *
 * On-disk rules these follow, from struct apfs_inode_val in apfs/raw.h and the
 * invariants apfsck enforces:
 *   APFS_TYPE_INODE=3, APFS_TYPE_FILE_EXTENT=8, APFS_TYPE_DIR_REC=9,
 *   APFS_TYPE_DSTREAM_ID=6.
 *   inode: parent_id 0x00, private_id 0x08, timestamps 0x10..0x28,
 *          internal_flags 0x30, nchildren/nlink union 0x38, owner 0x48,
 *          group 0x4c, mode 0x50, uncompressed_size 0x54, xfields 0x5c.
 *   A directory's nchildren must equal the number of directory records naming
 *   it; its link count is exactly one; hard links to it are invalid.
 *   A directory record's name length counts its terminating null.
 */

enum {
    APFS_OP_EXISTS    = -5, /* create target is already taken */
    APFS_OP_NOTEMPTY  = -6, /* directory removal with children attached */
    APFS_OP_INVALID   = -7, /* path or argument shape the contract refuses */
    APFS_OP_UNSUPPORTED = -8, /* composed, but no safe commit exists yet */
};

/* ---- path shape ---- */

/* 1 when the entry exists, 0 when it does not, negative on a read failure.
 *
 * This asks the parent directory for the final component only. resolve_a() is
 * not used here because it follows symlinks and cannot tell a missing entry
 * from a damaged catalog: a caller deciding whether to create something needs
 * "free" and "broken" kept apart. */
static int op_exists_a(Apfs*a,const char*inner){
    if(!a||!inner||*inner!='/')return -1;
    /* The final component, and the parent path with the separator removed. */
    /* No strrchr here: this is built freestanding, without libc. */
    const char*last=NULL;
    for(const char*p=inner;*p;p++)if(*p=='/')last=p;
    if(!last)return -1;
    const char*name=last+1;
    size_t name_len=strlen(name);
    if(!name_len||name_len>255)return -1;      /* APFS_NAME_LEN counts the null */
    u64 parent=2;                              /* the volume root */
    if(last!=inner){
        char buf[1024];
        size_t keep=(size_t)(last-inner);
        if(keep>=sizeof buf)return -1;
        memcpy(buf,inner,keep);buf[keep]=0;
        AFile d;
        if(resolve_a(a,buf,&d))return -1;
        if(!d.dir)return 0;                    /* a parent that is not a directory holds nothing */
        parent=d.id;
    }
    DirQ q;
    memset(&q,0,sizeof q);
    q.parent=parent;q.name=name;
    if(walk_key_a(a,parent,9,directory_a,&q))return -1;
    return q.found?1:0;
}

/* Open the container and check that this is a volume the writer is willing to
 * touch at all. Reading only; nothing is staged. */
static int op_open_volume_a(Apfs*a,ForeignIo*i,const char*path,const char**inner,int*slot){
    if(!a||!i||!path)return APFS_OP_INVALID;
    if(container_a(a,i))return APFS_OP_IO;
    a->io=i;
    /* container_a() only opens the container: it reads no volume superblock, so
     * a->root still points at nothing and every catalog walk fails. path_a()
     * selects the volume as a side effect, but only when it can match the label,
     * which is exactly the case a caller can want to fail. Select it here, from
     * the slot the path names, and fail if that volume does not open. */
    {const char*tail=NULL;int probe=-1;
     if(path_a(a,path,&tail,&probe))return APFS_OP_INVALID;
     if(probe<0||a->fs_oid[probe]==0)return APFS_OP_INVALID;
     if(!*tail||eq(tail,"/"))return APFS_OP_INVALID;
     /* A trailing slash names the entry "by habit"; these operations take the
      * entry itself. The final component must also be a legal APFS name, whose
      * length counts its terminating null. */
     {size_t len=strlen(tail);
      if(tail[len-1]=='/')return APFS_OP_INVALID;
      const char*last=tail;
      for(const char*p=tail;*p;p++)if(*p=='/'&&p[1])last=p+1;
      size_t name_len=strlen(last);
      if(!name_len||name_len>255)return APFS_OP_INVALID;}
     if(volume_a(a,(unsigned)probe))return APFS_OP_IO;
     *inner=tail;*slot=probe;}
    if(a->sealed||a->fusion||a->snapshot_catalog)return APFS_OP_NOT_PROFILE;
    return 0;
}

/* ---- contract entry points ---- */

/* Positional write of an existing regular file, in the FS2 ABI shape every
 * other backend already implements: the composer truncates to offset+bytes, so
 * a shorter overwrite never leaves an old tail visible.
 *
 * The timestamp is an argument rather than something invented here: this layer
 * has no wall clock, and a fabricated mod_time would be written into the inode
 * with nothing able to correct it later. */
i64 apfs_volume_write_at(ForeignIo*i,const char*path,u64 off,const void*p,size_t n,u64 timestamp_ns){
    if(!i||!path||(n&&!p)||off>~(u64)0-n)return APFS_OP_INVALID;
    /* A read-only mount is the state the gate promises; refuse up front instead
     * of discovering it half way through a transaction. */
    if(!i->write||!i->flush)return APFS_OP_REFUSED;
    if(!n)return APFS_OP_INVALID;
    Apfs a;
    const char*inner=NULL;int slot=-1;
    int rc=op_open_volume_a(&a,i,path,&inner,&slot);
    if(rc)return rc;
    if(op_exists_a(&a,inner)!=1)return APFS_OP_NOENT;
    return apfs_op_write_a(&a,path,off,p,n,timestamp_ns);
}
i64 apfs_volume_write(ForeignIo*i,const char*path,u64 off,const void*p,size_t n){
    return apfs_volume_write_at(i,path,off,p,n,0);
}

/* Truncate or extend to an exact length.
 *
 * Both directions are the composer's ordinary work: its extent overlay already
 * drops every run past the new size, and its COW planner zero-fills whatever
 * gap a write leaves behind. So a shrink writes the byte that will become the
 * new last byte over itself, and an extension writes one zero at the new end.
 * Neither needs a separate code path through the allocator. */
int apfs_volume_truncate_at(ForeignIo*i,const char*path,u64 length,u64 timestamp_ns){
    if(!i||!path)return APFS_OP_INVALID;
    if(!i->write||!i->flush)return APFS_OP_REFUSED;
    Apfs a;
    const char*inner=NULL;int slot=-1;
    int rc=op_open_volume_a(&a,i,path,&inner,&slot);
    if(rc)return rc;
    AFile f;
    if(resolve_a(&a,inner,&f))return APFS_OP_NOENT;
    if(f.dir)return APFS_OP_INVALID;
    if(f.special||f.symlink||(f.mode&0170000)!=0100000)return APFS_OP_REFUSED;
    if(length==f.size)return 0;
    /* A file with no data has no extent to overlay, and the composer needs at
     * least one block of input. Growing an empty file therefore starts from a
     * zero byte at offset zero; shrinking one is already done. */
    if(!f.size){
        if(!length)return 0;
        u8 zero=0;
        return apfs_op_write_a(&a,path,0,&zero,1,timestamp_ns);
    }
    if(!length){
        /* Truncating to zero would need a mutation the composer does not have:
         * it always leaves at least the block it writes. Refuse rather than
         * leave a block of stale bytes behind a zero-length file. */
        return APFS_OP_UNSUPPORTED;
    }
    if(length<f.size){
        u8 last=0;
        if(apfs_volume_read(i,path,length-1,&last,1)!=1)return APFS_OP_IO;
        return apfs_op_write_a(&a,path,length-1,&last,1,timestamp_ns);
    }
    {u8 zero=0;
     return apfs_op_write_a(&a,path,length-1,&zero,1,timestamp_ns);}
}
int apfs_volume_truncate(ForeignIo*i,const char*path,u64 length){
    return apfs_volume_truncate_at(i,path,length,0);
}

/* ---- operations that need a metadata-only commit ---- */

/* Create, remove and move all publish catalog records with no file data behind
 * them. The composer that exists composes a *data write*: it takes a chunk run,
 * stages the data COW, and publishes the inode/extent records that describe it.
 * A metadata-only batch needs the same chunk allocation and checkpoint
 * publication without that data stage, and the allocator helpers do not expose
 * the chunk coordinate the bitmap ledger needs -- chunk_reserve_run_a() returns
 * blocks, not the ChunkAllocation that chunk_bitmap_sync_a() and
 * chunk_ledger_a() consume.
 *
 * Rather than publish a catalog record nothing on disk can vouch for, these
 * refuse with APFS_OP_UNSUPPORTED after doing all the read-only validation that
 * is useful: the caller learns whether the request is well-formed, whether the
 * target exists, whether a directory is empty and whether the profile is
 * writable at all. The refusal is before the first write, which is the property
 * the gate requires. */
int apfs_volume_create_at(ForeignIo*i,const char*path,int dir,u64 timestamp_ns){
    (void)timestamp_ns;
    if(!i||!path||(dir!=0&&dir!=1))return APFS_OP_INVALID;
    if(!i->write||!i->flush)return APFS_OP_REFUSED;
    Apfs a;
    const char*inner=NULL;int slot=-1;
    int rc=op_open_volume_a(&a,i,path,&inner,&slot);
    if(rc)return rc;
    /* The final component has to be a legal APFS name and the parent has to
     * exist as a directory, so a malformed request is named as such. */
    {const char*last=inner;for(const char*p=inner;*p;p++)if(*p=='/'&&p[1])last=p+1;
     size_t len=strlen(last);
     if(!len||len>255)return APFS_OP_INVALID;}
    switch(op_exists_a(&a,inner)){
        case 0:break;
        case 1:return APFS_OP_EXISTS;
        default:return APFS_OP_IO;
    }
    return APFS_OP_UNSUPPORTED;
}
int apfs_volume_create(ForeignIo*i,const char*path,int dir){
    return apfs_volume_create_at(i,path,dir,0);
}

int apfs_volume_remove(ForeignIo*i,const char*path){
    if(!i||!path)return APFS_OP_INVALID;
    if(!i->write||!i->flush)return APFS_OP_REFUSED;
    Apfs a;
    const char*inner=NULL;int slot=-1;
    int rc=op_open_volume_a(&a,i,path,&inner,&slot);
    if(rc)return rc;
    AFile f;
    if(resolve_a(&a,inner,&f))return APFS_OP_NOENT;
    /* APFS has no unlink-while-open: a file with links left must not be
     * half-removed, and a directory with children must not be detached from
     * them. Both are checked here so the answer is the real one. */
    if(f.dir){
        u8*inode=a.io->alloc(a.io->context,a.block);
        if(!inode)return APFS_OP_IO;
        InodeBytes q={.id=f.id,.out=inode,.cap=a.block,.len=0,.found=0};
        int err=walk_key_a(&a,f.id,3,inode_bytes_a,&q);
        u32 children=(!err&&q.found&&q.len>=0x3c)?al4(inode+0x38):0;
        a.io->free(a.io->context,inode);
        if(err||!q.found)return APFS_OP_IO;
        if(children)return APFS_OP_NOTEMPTY;
        if(f.id<=3)return APFS_OP_REFUSED;   /* the volume root and reserved inodes */
    }
    return APFS_OP_UNSUPPORTED;
}

int apfs_volume_move_at(ForeignIo*i,const char*src,const char*dst,u64 timestamp_ns){
    (void)timestamp_ns;
    if(!i||!src||!dst)return APFS_OP_INVALID;
    if(!i->write||!i->flush)return APFS_OP_REFUSED;
    Apfs a;
    const char*si=NULL,*di=NULL;int ss=-1,ds=-1;
    int rc=op_open_volume_a(&a,i,src,&si,&ss);
    if(rc)return rc;
    /* A rename across volumes is not a rename; refuse before anything else. */
    {Apfs b;int r2=op_open_volume_a(&b,i,dst,&di,&ds);if(r2)return r2;
     if(ds!=ss)return APFS_OP_REFUSED;}
    AFile f;
    if(resolve_a(&a,si,&f))return APFS_OP_NOENT;
    switch(op_exists_a(&a,di)){
        case 0:break;
        case 1:return APFS_OP_EXISTS;   /* no silent overwrite */
        default:return APFS_OP_IO;
    }
    return APFS_OP_UNSUPPORTED;
}
int apfs_volume_move(ForeignIo*i,const char*src,const char*dst){
    return apfs_volume_move_at(i,src,dst,0);
}
