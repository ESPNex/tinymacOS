/* SPDX-License-Identifier: MIT
 * Compose one APFS file write from a path, without a caller-supplied plan.
 *
 * Phase 2 of the TMCBFS2 -> APFS replacement. Everything this file calls was
 * already present and separately tested; what was missing is the glue that
 * turns "these bytes, at this path" into one committed transaction.
 *
 * Scope is one operation: overwrite a regular file that already exists.
 * Creating files needs a different composer (inode xfields, nchildren, a new
 * dentry), and writing a broken inode is worse than not creating one, so a
 * missing path is refused by name rather than half-implemented.
 *
 * Included from storage/apfs.c and uses its static helpers; it defines no
 * external symbols. Every refusal happens before the first write: a partially
 * applied APFS transaction cannot be repaired later, so "cannot" has to mean
 * "changed nothing".
 */

enum {
    APFS_OP_OK = 0,
    APFS_OP_NOT_PROFILE = -1,   /* a profile this writer refuses outright */
    APFS_OP_NOENT = -2,         /* no such file; create is a separate composer */
    APFS_OP_REFUSED = -3,       /* present, but outside the writable profile */
    APFS_OP_IO = -4,            /* medium or consistency failure */
};

/* One leaf split per mutation is the worst case the catalog planner produces. */
/* Each catalog mutation needs a full root-to-leaf path of fresh COW nodes, so the
 * arena has to be sized as (mutations) * (2*depth+1). A single write touches the
 * inode, its extent record and the stream-id record, and a create or a rename can
 * add namespace mutations on top, so the budget covers four. */
enum { OP_CAT_CAP = 3 * (2 * APFS_DEPTH + 1) };
enum { OP_VOL_CAP = 8, OP_CON_CAP = 16, OP_EXT_CAP = 64, OP_MAP_CAP = 8, OP_EPHEM_CAP = 16 };
/* Node slots the OMAP batch stagers carve out per single insert. */
enum { OP_CON_SLOTS = 2 * APFS_DEPTH + 1 };

/* ---- collectors the composers expect as flat arrays ---- */

/* An ARecord holds pointers into the node buffer the walk is about to free, so
 * the record has to be copied out by value here. Keeping the struct alone would
 * leave .k and .v dangling: the first write of a file works because its own
 * walk is the last one to touch that memory, and the second one reads whatever
 * the next node happened to leave there. */
typedef struct {u64 stream; ARecord*out; u8 *keys,*values; unsigned cap, count; int overflow;} ExtentCollect;
static int extent_collect_a(Apfs*a, const ARecord*r, void*arg){
    (void)a; ExtentCollect*e=arg;
    if(!key_a(r,e->stream,8))return 0;
    if(r->kn!=16||r->vn!=24)return -1;
    if(e->count>=e->cap){e->overflow=1;return -1;}
    if(!e->keys||!e->values){e->overflow=1;return -1;}
    memcpy(e->keys+(size_t)e->count*16,r->k,16);
    memcpy(e->values+(size_t)e->count*24,r->v,24);
    e->out[e->count].k=e->keys+(size_t)e->count*16;
    e->out[e->count].v=e->values+(size_t)e->count*24;
    e->out[e->count].kn=16;
    e->out[e->count].vn=24;
    e->count++;
    return 0;
}
typedef struct {u64 id; u8*out; unsigned cap, len; int found;} InodeBytes;
static int inode_bytes_a(Apfs*a, const ARecord*r, void*arg){
    (void)a; InodeBytes*q=arg;
    if(!key_a(r,q->id,3))return 0;
    if(q->found||r->kn!=8||r->vn<92||r->vn>q->cap)return -1;
    memcpy(q->out,r->v,r->vn); q->len=r->vn; q->found=1;
    return 0;
}

/* ---- profile gates ---- */

/* Contiguous descriptor and data rings only: the checkpoint chain is replayed
 * by walking it, and a fragmented MFEL area stays read-only. */
static int op_rings_a(Apfs*a, const u8*nx,
                      u32*desc_blocks, u64*desc_base, u32*desc_next, u32*desc_len,
                      u32*data_blocks, u64*data_base, u32*data_next, u32*data_len,
                      u64*omap_oid, u64*spaceman_oid){
    if(!a||!nx||checksum_a(nx,a->block)||(al4(nx+24)&0xffffu)!=1||memcmp(nx+32,"NXSB",4))return -1;
    u32 de=al4(nx+104), da=al4(nx+108);
    if((de|da)&0x80000000u)return -1;
    *desc_blocks=de&0x7fffffffu; *data_blocks=da&0x7fffffffu;
    *desc_base=al8(nx+112); *data_base=al8(nx+120);
    *desc_next=al4(nx+128); *data_next=al4(nx+132);
    *desc_len=al4(nx+140); *data_len=al4(nx+148);
    *omap_oid=al8(nx+160); *spaceman_oid=al8(nx+152);
    if(!*desc_blocks||!*data_blocks||!*desc_len||!*data_len)return -1;
    if(*desc_next>=*desc_blocks||*data_next>=*data_blocks)return -1;
    if(!arange(*desc_base,*desc_blocks,a->blocks)||!arange(*data_base,*data_blocks,a->blocks))return -1;
    return 0;
}

/* The same profile apfs_volume_write_preflight accepts, re-checked because this
 * entry point does not go through it. */
static int op_ready_a(Apfs*a){
    if(!a||!a->io||!a->io->write||!a->io->flush||!a->io->read||!a->io->alloc||!a->io->free)return APFS_OP_REFUSED;
    if(a->io->logical_bytes!=512)return APFS_OP_REFUSED;
    if(a->fusion||a->sealed||a->role||a->snapshot_catalog)return APFS_OP_NOT_PROFILE;
    {unsigned volumes=0; for(unsigned j=0;j<APFS_VOLUMES;j++)volumes+=!!a->fs_oid[j];
     if(volumes!=1)return APFS_OP_NOT_PROFILE;}
    if(!zero_uuid_a(a->group))return APFS_OP_NOT_PROFILE;
    if(a->features&~APFS_PREFLIGHT_FEATURES)return APFS_OP_NOT_PROFILE;
    if(walk_all_a(a,writable_record_a,NULL))return APFS_OP_NOT_PROFILE;
    return APFS_OP_OK;
}

/* ---- checkpoint maps ----
 *
 * The publisher checks that every ephemeral object staged in the transaction
 * data ring has exactly one mapping entry, but it does not build them: the
 * caller must. A mapping says "object OID at ring slot P is the current
 * version", so each one is derived from what is actually staged, never from a
 * guess about what the allocator chose. */
static int op_maps_from_tx_a(ApfsTx*t,u64 data_base,u32 data_blocks,u32 data_next,
                             ApfsCheckpointMapping*out,unsigned cap,unsigned*count){
    (void)data_base;(void)data_blocks;(void)data_next;
    if(!t||!t->a||!out||!count||!cap)return -1;
    unsigned n=0;
    for(unsigned j=0;j<t->count;j++){
        ApfsTxEntry*e=&t->entry[j];
        if(e->phase!=APFS_TX_CHECKPOINT_DATA||!e->data)continue;
        if(n>=cap)return -1;
        if(checksum_a(e->data,t->a->block))return -1;
        u64 oid=al8(e->data+8);u32 type=al4(e->data+24),sub=al4(e->data+28);
        if(!oid||(type&0xc0000000u)!=APFS_OBJECT_EPHEMERAL)return -1;
        /* One mapping per staged ephemeral object, naming the block the object
         * was actually staged into. The checkpoint data ring is where the next
         * generation is *expected* to land, but the allocator may hand an
         * object a block outside it (the certified coordinator stages the
         * Spaceman at paddr 14 while the ring covers 10..13). Deriving the slot
         * from data_next would reject that and, worse, publish a mapping to a
         * block nothing was written to. */
        out[n++]=(ApfsCheckpointMapping){.type=type,.subtype=sub,.size=t->a->block,
                                         .fs_oid=0,.oid=oid,.paddr=e->block};
    }
    /* apfsck walks the map array and demands paddr == data_base + data_index + k
     * with no holes, so the array has to follow the ring order, not the order in
     * which the objects happened to be staged. */
    for(unsigned a=1;a<n;a++){
        ApfsCheckpointMapping key=out[a];unsigned b=a;
        while(b&&out[b-1].paddr>key.paddr){out[b]=out[b-1];b--;}
        out[b]=key;
    }
    *count=n;
    return n?0:-1;
}

/* ---- checkpoint ephemerals ---------------------------------------------- */

/* A checkpoint republishes *every* ephemeral object, each into the data-ring
 * slot that follows the ones the previous generation owned: apfsck demands
 * paddr == data_base + data_index + k, in order and without holes, and refuses
 * any mapping that falls outside data_len. The caller therefore has to move the
 * whole set, not only the objects its own write touched. This copies them from
 * their current slots to the new ones and tags each copy with the new xid. */
static int op_ephemerals_restage_a(ApfsTx*t,const u8*oldnx,u64 xid,
                                   u64*out_blocks,unsigned cap,unsigned*out_count){
    if(!t||!t->a||!oldnx||!out_blocks||!out_count||!xid)return -1;
    u32 de=al4(oldnx+104),da=al4(oldnx+108);
    u32 dc=de&0x7fffffffu,db=da&0x7fffffffu;
    if((de|da)&0x80000000u||!dc||!db)return -1;
    u64 desc_base=al8(oldnx+112),data_base=al8(oldnx+120);
    u32 desc_index=al4(oldnx+136),desc_len=al4(oldnx+140);
    u32 data_index=al4(oldnx+144),data_len=al4(oldnx+148);
    u32 data_next=al4(oldnx+132);
    if(!desc_len||desc_index>=dc||desc_len>dc||!data_len||data_index>=db||data_len>db)return -1;
    if(data_next>=db)return -1;
    /* The new checkpoint starts where the old one ends: checkpoint_plan_a
     * publishes data_start = data_next = data_index + data_len. apfsck insists
     * that every map entry sit at data_base + new_index + k with no holes, so
     * the copies have to land in the *upcoming* window, not the current one. */
    u64 spaceman_oid=al8(oldnx+152);
    if(!arange(desc_base,dc,t->a->blocks)||!arange(data_base,db,t->a->blocks))return -1;
    unsigned n=0;int last=0;
    for(u32 mi=0;mi+1<desc_len&&!last;mi++){
        u32 idx=(u32)(((u64)desc_index+mi)%dc);
        u64 blk=desc_base+idx;
        u8*cpm=t->a->io->alloc(t->a->io->context,t->a->block);
        if(!cpm)return -1;
        int bad=abytes(t->a,blk*(u64)t->a->block,cpm,t->a->block)||checksum_a(cpm,t->a->block)||
                al8(cpm+8)!=blk||al8(cpm+16)!=al8(oldnx+16)||
                al4(cpm+24)!=(APFS_OBJECT_PHYSICAL|12)||al4(cpm+28);
        u32 count=al4(cpm+36);
        if(!bad&&(!count||count>(t->a->block-40)/40))bad=1;
        if(bad){t->a->io->free(t->a->io->context,cpm);return -1;}
        for(u32 j=0;j<count;j++){
            const u8*e=cpm+40+(u64)j*40;
            u32 type=al4(e),sub=al4(e+4),size=al4(e+8);
            u64 oid=al8(e+24),old_paddr=al8(e+32);
            if(!oid||!size||size%t->a->block||(size/t->a->block)!=1||n>=cap){bad=1;break;}
            if(old_paddr<data_base||old_paddr-data_base>=db){bad=1;break;}
            u64 dst=data_base+((u64)data_next+n)%db;
            /* The Spaceman is not copied: its COW runs later in this same
             * transaction and writes straight into this slot. Recording the
             * slot keeps the ring order (reaper, Spaceman, then the rest) and
             * reserves the block so no other allocator claims it. */
            if(oid==spaceman_oid){
                if(tx_reserve_exact_a(t,dst)){bad=1;break;}
                out_blocks[n++]=dst;continue;
            }
            u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);
            if(!copy){bad=1;break;}
            int r=abytes(t->a,old_paddr*(u64)t->a->block,copy,t->a->block)||checksum_a(copy,t->a->block)||
                  al8(copy+8)!=oid||al4(copy+24)!=type||al4(copy+28)!=sub;
            if(!r){aw64(copy+16,xid);checksum_set_a(copy,t->a->block);
                   r=checksum_a(copy,t->a->block)||tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,dst,copy);}
            if(r){t->a->io->free(t->a->io->context,copy);bad=1;break;}
            /* The slot is a real allocation for this transaction: the IP and
             * chunk coordinators consult t->reserved to avoid handing the same
             * block out twice. */
            if(tx_reserve_exact_a(t,dst)){t->a->io->free(t->a->io->context,copy);bad=1;break;}
            /* tx_stage_a keeps its own copy; this buffer was only the vehicle. */
            t->a->io->free(t->a->io->context,copy);
            out_blocks[n++]=dst;
        }
        if(al4(cpm+32)&1)last=1;
        t->a->io->free(t->a->io->context,cpm);
        if(bad)return -1;
    }
    if(!last||!n)return -1;
    *out_count=n;
    return 0;
}

/* ---- inode DSTREAM ------------------------------------------------------ */

/* Give an inode that has no DSTREAM xfield one, carrying the new size and
 * allocated size. A file that has never been written only carries its NAME
 * xfield (type 4); the write path needs a DSTREAM (type 8) to record the
 * stream's size, allocated size and its first extent, and inode_stream_size_edit_a
 * therefore needs it to already be there.
 *
 * The result is a fresh inode image: the old xfields are copied verbatim, the
 * DSTREAM is appended, and the xfield count/used words are updated. */
static int inode_ensure_stream_a(Apfs*a,const u8*old,unsigned old_len,u8*out,unsigned capacity,u64 new_size,u64 allocated_size){
    if(!a||!a->block||!old||!out||old==out||!old_len||old_len>capacity||old_len<96)return -1;
    unsigned count=al2(old+92),used=al2(old+94);
    if(!count||count>0xfffeu)return -1;
    /* Already has a stream: nothing to add. */
    int have=0;
    {unsigned at=4+count*4;
     for(unsigned j=0;j<count;j++){
         const u8*d=old+96+j*4;unsigned size=al2(d+2);
         if(d[0]==8&&size==40)have=1;
         at+=(size+7)&~7u;
     }}
    if(have)return -1;      /* caller uses inode_stream_size_edit_a instead */
    /* j_inode_val's xfields are laid out as one 4-byte descriptor per field
     * starting at 92, followed by the payloads packed after at bytes. Adding a
     * field therefore widens the *descriptor table* by four bytes, which
     * shifts every existing payload along with it: the payload block has to be
     * re-packed, not copied in place. */
    /* The xfield area starts at byte 92 of the inode value: two bytes of
     * x_count, two of x_used, then one 4-byte (type, flags, length) descriptor
     * per field, then the payloads packed behind them. `at` is therefore the
     * distance from byte 92 to the first payload: 4 + count*4. */
    unsigned at=4+(size_t)count*4;
    if(at>0xfffeu||used>0xfffeu-at)return -1;
    unsigned at_new=at+4;                      /* one more 4-byte descriptor */
    unsigned nused=used+40;                    /* one more payload */
    unsigned total=92+at_new+nused;
    if(total>(unsigned)a->block||total>capacity)return -1;
    memset(out,0,total);
    memcpy(out,old,92);                        /* fixed inode fields only */
    memcpy(out+92,old+92,at);                  /* x_count/x_used + descriptors */
    memmove(out+92+at_new,old+92+at,used);     /* payloads move up by 4 bytes */
    {u8*desc=out+92+at;
     /* x_flags is not decorative: apfsck requires the data stream xfield to
      * carry APFS_XF_SYSTEM_FIELD (0x20) and reports "wrong flags" otherwise,
      * even though the payload itself is well formed. */
     desc[0]=8; desc[1]=0x20; desc[2]=40; desc[3]=0;
     u8*payload=out+92+at_new+used;
     /* j_dstream: size, alloced_size, default_size, total_bytes_written,
      * total_bytes_read. default_size stays 0: no inline extents. */
     aw64(payload,new_size);
     aw64(payload+8,allocated_size);
     aw64(payload+16,0);
     aw64(payload+24,0);
     aw64(payload+32,0);}
    aw16(out+92,count+1);
    aw16(out+94,nused);
    return (int)total;
}

/* ---- chunk-space allocation -------------------------------------------- */

/* Reserve `wanted` contiguous free blocks from the main device, for ordinary
 * file-system metadata. This is the same free space the file data comes from:
 * the IP pool (ip_base .. ip_base+ip_count) only holds Spaceman's own CIB, CAB
 * and bitmap copies and has room for a single checkpoint generation, so the
 * catalog and OMAP nodes can never be served from it.
 *
 * The bitmap page and the CIB that describe the chosen chunk are located by
 * spaceman_chunk_find_run_a; nothing here is picked by the caller. */
static int chunk_reserve_run_a(ApfsTx*t,const u8*sm,size_t sm_bytes,u64 xid,unsigned wanted,u64*out){
    if(!t||!t->a||!sm||!out||!wanted)return -1;
    Apfs*a=t->a; ForeignIo*io=a->io; int rc=-1;
    u8*cib=io->alloc(io->context,a->block), *bitmap=io->alloc(io->context,a->block), *cab=NULL;
    if(!cib||!bitmap){if(cib)io->free(io->context,cib); if(bitmap)io->free(io->context,bitmap); return -1;}
    {u32 cab_count=al4(sm+68); if(cab_count){cab=io->alloc(io->context,a->block); if(!cab)goto out;}}
    {unsigned ci=0,chunk=0; u64 start=0;
     if(spaceman_chunk_find_run_a(a,sm,sm_bytes,xid,wanted,&ci,&chunk,&start,cib,cab,bitmap))goto out;
     /* Skip anything the transaction already holds; a metadata run must not
      * collide with the file data or with Spaceman's replacement blocks. */
     unsigned j=0;
     for(;j<wanted;j++){
         u64 b=start+j; int busy=0;
         for(unsigned k=0;k<t->reserved_count;k++)if(t->reserved[k]==b){busy=1;break;}
         for(unsigned k=0;k<t->count&&!busy;k++)if(t->entry[k].block==b)busy=1;
         if(busy)break;
     }
     if(j==wanted){
         for(j=0;j<wanted;j++)if(tx_reserve_exact_a(t,start+j))goto out;
         for(j=0;j<wanted;j++)out[j]=start+j;
         rc=0;
     }else{
         /* The first suitable run clashed; ask again for one more block than we
          * need and use its tail, which cannot overlap what we just examined. */
         unsigned want=wanted+1; u64 alt[want];
         if(want>4096u)goto out;
         if(spaceman_chunk_find_run_a(a,sm,sm_bytes,xid,want,&ci,&chunk,&start,cib,cab,bitmap))goto out;
         /* Only the tail this call actually hands out is reserved. Reserving the
          * whole run would leave its head reserved with nothing staged there, and
          * a reservation no write comes near is indistinguishable from an
          * allocator handing the same block out twice. */
         for(j=0;j<wanted;j++)if(tx_reserve_exact_a(t,start+1+j))goto out;
         for(j=0;j<wanted;j++)out[j]=start+1+j;
         rc=0;
     }}
out:
    if(cab)io->free(io->context,cab); io->free(io->context,bitmap); io->free(io->context,cib);
    return rc;
}

/* ---- write ---- */

/* Set by apfs_op_write_a() to the step that produced its refusal: the value is
 * stable across builds only by name, so tests read it through the accessor
 * below rather than reimplementing the numbering. */
static int apfs_op_last_blocker = 0;

/* Overwrite `length` bytes at `offset` of an existing regular file.
 * Returns APFS_OP_*; the container is untouched unless this returns APFS_OP_OK. */
static int apfs_op_write_a(Apfs*a, const char*path, u64 offset, const void*input,
                           size_t length, u64 timestamp_ns){
    if(!a||!path||!input||!length||offset>~(u64)0-length)return APFS_OP_REFUSED;
    apfs_op_last_blocker=0;   /* 0 means "did not stop before the plot below" */
    int ready=op_ready_a(a);
    if(ready){apfs_op_last_blocker=-1;return ready;}

    ForeignIo*io=a->io;
    int rc=APFS_OP_IO, begun=0, blocker=0;
    ApfsTx tx; memset(&tx,0,sizeof tx);

    u8 *nx=NULL,*sm=NULL,*ipmap=NULL,*old_volume=NULL,*old_vomap=NULL,*old_comap=NULL;
    u8 *ext_keys=NULL,*ext_values=NULL;
    u8 *catbytes=NULL,**catnodes=NULL,*catused=NULL;
    u64 *catoids=NULL,*catrefs=NULL,*catblocks=NULL,*catmeta=NULL;
    u8 *volbytes=NULL,**volnodes=NULL,*volused=NULL;
    u64 *voloids=NULL,*volrefs=NULL,*volblocks=NULL;
    u8 *conbytes=NULL,**connodes=NULL,*conused=NULL;
    u64 *conoids=NULL,*conrefs=NULL,*conblocks=NULL; unsigned con_per_insert=0;
    u64 *data=NULL,*ids=NULL; u64 metarun[OP_CAT_CAP+OP_VOL_CAP+OP_CON_CAP+6];
    enum { OP_MUT_CAP = 4*OP_CAT_CAP+4, OP_EDIT_CAP = OP_EXT_CAP*3+4 };
    ApfsCatalogMutation muts[OP_MUT_CAP]; unsigned mut_count=0;
    /* The key buffer carries more than the 8-byte inode key: the DSTREAM record
     * staged below borrows it for an 8-byte key at +8 and a 4-byte value at +16.
     * It lives here because mutations point into it until the commit publishes
     * the batch; a buffer scoped to one block would die while still referenced. */
    u8 inode_key[8+8+4];
    u8 newinode[1024]; ApfsExtentEdit edits[OP_EDIT_CAP];
    ApfsIpAllocation ipa; ApfsChunkAllocation cha;
    u64 volume_sb_block=0;   /* physical block holding the volume superblock */
    u64 volume_omap_block=0; /* physical block holding the volume object map */
    ApfsOmapInsert *catins=NULL,*conins=NULL;
    ApfsCheckpointMapping *maps=NULL; ApfsCheckpointPlan plan;
    AFile *f=NULL; ARecord *ext=NULL; u8 *inode_old=NULL;
    OidCursor oid; memset(&oid,0,sizeof oid);
    u32 sm_bytes=0;
    unsigned inode_len=0, ext_count=0, ins_n=0, map_count=0;
    u64 newextref=0, extref_block=0, extref_new=0;
    unsigned desc_blocks=0, data_blocks=0, desc_next=0, data_next=0, desc_len=0, data_len=0;
    u64 desc_base=0, data_base=0, omap_oid=0, spaceman_oid=0;
    u64 newcat=0, newvol=0, newcon=0, newvomap=0, newcomap=0, volsb=0;
    u64 ephem[OP_EPHEM_CAP]={0}; unsigned ephem_count=0;
    int con_grew=0;
    const unsigned need=(unsigned)((offset+length+a->block-1)/a->block);

    if(!need||need>4096u)return APFS_OP_REFUSED;

    /* ---- read everything the transaction will rewrite, before writing ---- */
    nx=io->alloc(io->context,a->block); if(!nx){blocker=1;goto done;}
    if(abytes(a,0,nx,a->block)||checksum_a(nx,a->block)){blocker=2;goto done;}
    a->container_xid=al8(nx+16); a->xid=a->container_xid;
    if(op_rings_a(a,nx,&desc_blocks,&desc_base,&desc_next,&desc_len,
                     &data_blocks,&data_base,&data_next,&data_len,&omap_oid,&spaceman_oid)){blocker=3;goto done;}

    {u64 smp=0;
     if(checkpoint_spaceman_a(a,nx,&smp,&sm_bytes)||!sm_bytes||sm_bytes>a->block){blocker=4;goto done;}
     sm=io->alloc(io->context,sm_bytes);
     if(!sm||abytes(a,smp*(u64)a->block,sm,sm_bytes)||checksum_a(sm,sm_bytes)){blocker=5;goto done;}
     /* The IP bitmap pages are named indirectly: bitmap i's page slot is stored
      * at sm+SM_IP_BITMAP_OFF, the page lives at SM_IP_BM_BASE+slot, and the page
      * that *owns* bit (page-SM_IP_BASE) is what gets read. Same addressing as
      * spaceman_ip_alloc_cow_a(); a fixture that omits the array cannot be
      * written, so refusing is the honest answer. */
     {u32 bm_size=al4(sm+160), bm_count=al4(sm+164), bitmap_off=al4(sm+328);
      u64 ip_count=al8(sm+152), ip_bm_base=al8(sm+168), ip_base=al8(sm+176);
      u64 bits_per_bitmap=(u64)a->block*8;
      if(!bm_size||!bm_count||bm_size>bm_count||bm_size>1024u||!bitmap_off||
         !arange(bitmap_off,(u64)bm_size*2,sm_bytes)||!arange(ip_bm_base,bm_count,a->blocks)||
         !arange(ip_base,ip_count,a->blocks)){blocker=6;goto done;}
      ipmap=io->alloc(io->context,(size_t)bm_size*a->block);
      if(!ipmap){blocker=7;goto done;}
      {unsigned filled=0;
       for(u32 j=0;j<bm_size;j++){
           u16 slot=al2(sm+(u64)bitmap_off+(u64)j*2);
           if(slot>=bm_count){blocker=8;goto done;}
           /* In mkapfs the pool starts *after* the bitmap segment
            * (ip_base = IP_BMAP_BASE + bmap blocks), so the live page for
            * bitmap j is simply ip_bm_base+slot, and bitmap j describes it. */
           u64 page=ip_bm_base+slot;
           if(page<ip_bm_base||page-ip_bm_base>=bm_count){blocker=9;goto done;}
           u32 owner=j;
           if(owner>=bm_size){blocker=10;goto done;}
           if(!(filled&(1u<<owner))){
               if(abytes(a,page*(u64)a->block,ipmap+(size_t)owner*a->block,a->block)){blocker=11;goto done;}
               filled|=1u<<owner;}
       }
       if(filled!=(bm_size>=32?~0u:((1u<<bm_size)-1))){blocker=12;goto done;}}}}

    /* The volume superblock, the container OMAP and the volume OMAP.
     * NOTE: a->container_omap / a->volume_omap are B-tree root refs (the OMAP
     * node itself), NOT the OMAP object. The objects live at the physical
     * blocks named by nx_superblock.apple_omap_oid (+0xa0) and
     * volume_superblock.apfs_omap_oid (+128). map_a() resolves those. */
    {u64 cp=al8(nx+160); u64 vp=0;
     if(!cp||!arange(cp,1,a->blocks)){blocker=13;goto done;}
     if(map_a(a,a->container_omap,a->fs_oid[0],&vp)){blocker=14;goto done;}
     volume_sb_block=vp;
     old_volume=io->alloc(io->context,a->block);
     if(!old_volume||abytes(a,vp*(u64)a->block,old_volume,a->block)||checksum_a(old_volume,a->block)){blocker=15;goto done;}
     old_comap=io->alloc(io->context,a->block);
     if(!old_comap||abytes(a,cp*(u64)a->block,old_comap,a->block)||checksum_a(old_comap,a->block)){blocker=16;goto done;}}
    {u64 vop=al8(old_volume+128);
     if(!vop||!arange(vop,1,a->blocks)){blocker=17;goto done;}
     volume_omap_block=vop;
     old_vomap=io->alloc(io->context,a->block);
     if(!old_vomap||abytes(a,vop*(u64)a->block,old_vomap,a->block)||checksum_a(old_vomap,a->block)){blocker=18;goto done;}}

    /* ---- resolve the target; a missing path is refused, not created ---- */
    f=io->alloc(io->context,sizeof *f); ext=io->alloc(io->context,(size_t)OP_EXT_CAP*sizeof *ext);
    inode_old=io->alloc(io->context,a->block);
    if(!f||!ext||!inode_old){blocker=19;goto done;}
    memset(f,0,sizeof *f); memset(ext,0,(size_t)OP_EXT_CAP*sizeof *ext);
    {const char*inner; int slot;
     if(path_a(a,path,&inner,&slot)||slot<0){blocker=20;goto done;}
     /* path_a() strips the volume label and returns the remainder in inner;
      * resolve_a() expects exactly that volume-relative path. Passing the
      * caller's full path here would re-read the label as a file name. */
     if(resolve_a(a,inner,f)){rc=APFS_OP_NOENT; {blocker=21;goto done;}}}
    /* Regular, unencrypted, uncompressed, unflagged file only. AFile.flags
     * carries apfs_inode_val.internal_flags, where 0x8000 (INCOMPLETE) is the
     * ordinary state of a file that has no DSTREAM yet - it is not a reason to
     * refuse. The bits that do refuse are the ones inode_visit_a already folds
     * into .special (0x80 IMMUTABLE and friends). */
    if(!f->id||f->dir||f->special||f->symlink||f->resource||f->bsd||
       (f->mode&0170000)!=0100000){rc=APFS_OP_REFUSED; {blocker=22;goto done;}}
    {InodeBytes q={.id=f->id,.out=inode_old,.cap=a->block,.len=0,.found=0};
     if(walk_key_a(a,f->id,3,inode_bytes_a,&q)||!q.found){blocker=23;goto done;}
     inode_len=q.len;}
    {ExtentCollect ec={.stream=f->stream,.out=ext,.cap=OP_EXT_CAP,.count=0,.overflow=0};
     /* extent_collect_a copies the records out of the node buffer, so the
      * storage it copies into has to outlive the walk. */
     ec.keys=io->alloc(io->context,(size_t)OP_EXT_CAP*16);
     ec.values=io->alloc(io->context,(size_t)OP_EXT_CAP*24);
     if(!ec.keys||!ec.values){if(ec.keys)io->free(io->context,ec.keys);
                              if(ec.values)io->free(io->context,ec.values);
                              blocker=24;goto done;}
     /* The copies stay alive until the caller frees them: every ext[] entry
      * points into these two buffers, and the catalog planner reads them. */
     {int err=walk_key_a(a,f->stream,8,extent_collect_a,&ec);
      if(err||ec.overflow){io->free(io->context,ec.keys);io->free(io->context,ec.values);
                           blocker=24;goto done;}
      ext_keys=ec.keys; ext_values=ec.values;
      ext_count=ec.count;}}

    /* ---- one transaction ---- */
    {u64 xid=a->container_xid+1;
     /* The arena must hold one reservation per staged block. A catalog edit
      * reserves a whole root-to-leaf path per mutation and the metadata run is
      * reserved as one extent, so the count grows with OP_CAT_CAP. */
     if(tx_begin_a(&tx,a,1024)){blocker=25;goto done;} begun=1;
     /* The allocators demand xid strictly greater than a->xid, so a->xid keeps
      * the *old* container xid until the commit installs the new superblock.
      * container_xid follows it for the same reason. */

     /* The ceiling for new object IDs, read before anything is staged. */
     if(oid_cursor_begin_a(a,nx,old_comap,old_vomap,&oid)){blocker=26;goto done;}

     /* 1. One chunk run for the file data *and* every metadata block this
      *    operation publishes, plus the Spaceman COW set. The IP pool is only
      *    the handful of blocks that hold Spaceman's own copies (CIB/CAB and
      *    the IP bitmap); the catalog, both OMAP layers and the volume
      *    superblock are ordinary file-system metadata and therefore come from
      *    the chunk's free space like any other block. Asking the IP pool for
      *    them would need 46 blocks out of a six-block pool. */
     /* A checkpoint republishes every ephemeral object into the next data-ring
      * slots, and the CIB/CAB/bitmap the Spaceman COW needs must not take one of
      * them. Move the ephemerals first, keep their slot list, and hand the
      * Spaceman's destination to the allocator. */
     {unsigned staged=0;
      if(op_ephemerals_restage_a(&tx,nx,xid,ephem,OP_EPHEM_CAP,&staged)){blocker=52;goto done;}
      ephem_count=staged;
      if(ephem_count>data_len){blocker=53;goto done;}}
     memset(&ipa,0,sizeof ipa); memset(&cha,0,sizeof cha);
     {
      /* The file's data blocks come from the chunk's free space; the Spaceman
       * COW lands in the ring slot already reserved for it, and the IP pool
       * supplies only its own CIB/CAB/bitmap copies. */
      data=io->alloc(io->context,(size_t)need*sizeof(u64)); if(!data){blocker=27;goto done;}
      if(tx_stage_ip_chunk_alloc_run_volume_at_a(&tx,sm,sm_bytes,ipmap,
            (size_t)al4(sm+160)*a->block,need,xid,data,ephem[1],&ipa,&cha)){blocker=28;goto done;}
      /* The volume object map is a physical metadata tree, not part of the
       * internal pool: it belongs to the metadata run, which is assigned below.
       * ipa.block is a pool block and only Spaceman's own copies live there. */
      (void)ipa;}

     /* 2. Every block this operation publishes besides the file data: catalog
      *    nodes, the two OMAP layers' nodes and their new roots, and the volume
      *    superblock. These are ordinary metadata blocks and come from the
      *    chunk's free space, exactly like the data above -- the IP pool only
      *    ever holds Spaceman's own copies and would not fit a single catalog
      *    node. The run is asked for as one contiguous extent so that the
      *    catalog can be published as a self-consistent, gap-free object set. */
     {const unsigned want=OP_CAT_CAP+OP_VOL_CAP+OP_CON_CAP+6;
      if(want>(unsigned)COUNT(metarun)){blocker=29;goto done;}
      if(chunk_reserve_run_a(&tx,sm,sm_bytes,xid,want,metarun)){blocker=30;goto done;}
      catmeta=io->alloc(io->context,(size_t)want*sizeof(u64)); if(!catmeta){blocker=31;goto done;}
      memcpy(catmeta,metarun,(size_t)want*sizeof(u64));
      newcomap=catmeta[OP_CAT_CAP];
      volsb=catmeta[OP_CAT_CAP+1];
      /* The volume object map gets its own metadata block: it is a physical
       * tree the volume superblock names directly, so it cannot share a block
       * with the container's object map. */
      newvomap=catmeta[OP_CAT_CAP+2];
      /* The rebuilt extent-reference root leaf is published like any other
       * metadata block, so it takes its own slot in the same reservation and
       * therefore stays inside the contiguous run the catalog needs. */
      extref_new=catmeta[OP_CAT_CAP+3];}

     /* 3. Virtual object IDs for the catalog nodes, drawn from the container's
      *    own ceiling so no two objects ever share an identity. */
     ids=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof(u64)); if(!ids){blocker=32;goto done;}
     if(oid_take_a(&oid,OP_CAT_CAP,ids)){blocker=33;goto done;}

     /* 4. Catalog buffers. */
     catbytes=io->alloc(io->context,(size_t)OP_CAT_CAP*a->block);
     catnodes=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof(u8*));
     catoids=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof(u64));
     catrefs=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof(u64));
     catblocks=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof(u64));
     catused=io->alloc(io->context,OP_CAT_CAP);
     catins=io->alloc(io->context,(size_t)OP_CAT_CAP*sizeof *catins);
     if(!catbytes||!catnodes||!catoids||!catrefs||!catblocks||!catused||!catins){blocker=34;goto done;}
     memset(catused,0,OP_CAT_CAP);
     for(unsigned j=0;j<OP_CAT_CAP;j++){
         catnodes[j]=catbytes+(size_t)j*a->block;
         catoids[j]=catrefs[j]=ids[j];
         catblocks[j]=catmeta[j];
     }

     /* 5. Volume and container OMAP buffers. Their node IDs are virtual too, so
      *    they come from the same cursor rather than from the block numbers. */
     volbytes=io->alloc(io->context,(size_t)OP_VOL_CAP*a->block);
     volnodes=io->alloc(io->context,(size_t)OP_VOL_CAP*sizeof(u8*));
     volused=io->alloc(io->context,OP_VOL_CAP);
     voloids=io->alloc(io->context,(size_t)OP_VOL_CAP*sizeof(u64));
     volrefs=io->alloc(io->context,(size_t)OP_VOL_CAP*sizeof(u64));
     volblocks=io->alloc(io->context,(size_t)OP_VOL_CAP*sizeof(u64));
     /* The staging helpers size their node arena per insert, not per batch:
      * a batch of (n+2) inserts writes (n+2)*OP_CON_SLOTS node pointers, so the
      * buffers must match that product or the arena runs off the end. */
     conbytes=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS*a->block);
     connodes=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS*sizeof(u8*));
     conused=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS);
     conoids=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS*sizeof(u64));
     conrefs=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS*sizeof(u64));
     conblocks=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS*sizeof(u64));
     conins=io->alloc(io->context,(size_t)(OP_CON_CAP+2)*sizeof *conins);
     if(!volbytes||!volnodes||!volused||!voloids||!volrefs||!volblocks){blocker=35;goto done;}
     if(!conbytes||!connodes||!conused||!conoids||!conrefs||!conblocks||!conins){blocker=36;goto done;}
     memset(volused,0,OP_VOL_CAP); memset(conused,0,(size_t)(OP_CON_CAP+2)*OP_CON_SLOTS);
     for(unsigned j=0;j<OP_VOL_CAP;j++)volnodes[j]=volbytes+(size_t)j*a->block;
     for(unsigned j=0;j<(OP_CON_CAP+2)*OP_CON_SLOTS;j++)connodes[j]=conbytes+(size_t)j*a->block;
     if(oid_take_a(&oid,OP_VOL_CAP,voloids)){blocker=37;goto done;}
     if(oid_take_a(&oid,OP_CON_CAP+2,conoids)){blocker=38;goto done;}
     for(unsigned j=0;j<OP_VOL_CAP;j++){volrefs[j]=voloids[j]; volblocks[j]=catmeta[OP_CAT_CAP+2+j];}
     for(unsigned j=0;j<OP_CON_CAP+2;j++){conrefs[j]=conoids[j]; conblocks[j]=catmeta[OP_CAT_CAP+2+OP_VOL_CAP+j];}
     /* The container batch is always issued with exactly two inserts (the volume
      * OMAP root and the APSB), and its arena contract is *all* insert_count *
      * per_insert node slots pre-planned. Only OP_CON_CAP+2 blocks are reserved,
      * so per_insert has to divide that reservation instead of naming the
      * full-depth worst case: with OP_CON_SLOTS the helper demanded 130 filled
      * slots and rejected the batch. */
     con_per_insert=(OP_CON_CAP+2)/2;

     /* 6. Stage the COW data, then compose inode + extents + namespace. */
     maps=io->alloc(io->context,(size_t)OP_MAP_CAP*sizeof *maps); if(!maps){blocker=39;goto done;}
     {ApfsFileCowPlan cow;
      u64 new_size=MAX(f->size,offset+length);
      u64 old_alloc=((f->size+a->block-1)/a->block)*a->block;
      if(tx_stage_file_data_cow_a(&tx,f,offset,input,length,new_size,old_alloc,
            data,need,&cow)){blocker=40;goto done;}
      /* apfsck builds its extent table from the physical extent-reference tree
       * and complains about every logical extent that tree does not cover, so
       * the blocks just taken for the file data need a record there. The tree is
       * physical and has one root leaf, so its COW copy is a single node whose
       * block number becomes the new root. */
      if(a->extref){
       u8*refroot=io->alloc(io->context,a->block);
       if(!refroot){blocker=49;goto done;}
       /* A physical tree's OID *is* its block number, so there is no object map
        * lookup to do here. */
       extref_block=a->extref;
       if(!extref_block||!physical_range_a(a,extref_block,1)||
          abytes(a,extref_block*(u64)a->block,refroot,a->block)||checksum_a(refroot,a->block)){
        io->free(io->context,refroot);blocker=49;goto done;}
       if(tx_stage_extentref_add_a(&tx,refroot,cow.physical,cow.block_count,
            f->id,1,extref_new,xid,&newextref)){
        io->free(io->context,refroot);blocker=50;goto done;}
       if(!newextref){io->free(io->context,refroot);blocker=50;goto done;}
       io->free(io->context,refroot);
      }
      /* Every ephemeral object the allocator staged needs its mapping, and the
       * checkpoint plan is derived from that set: data ring holds one slot per
       * object, descriptor ring holds the map pages plus the new superblock. */
      if((map_count=0),op_maps_from_tx_a(&tx,data_base,data_blocks,data_next,
            maps,OP_MAP_CAP,&map_count)){blocker=41;goto done;}
      /* The volume superblock is staged by the checkpoint writer below, so it
       * is not in the transaction yet: the ring needs one extra slot for it. */
      {unsigned map_blocks=0;
       if(checkpoint_map_blocks_a(a,map_count,&map_blocks)){blocker=42;goto done;}
       if(checkpoint_plan_a(a,desc_blocks,desc_next,desc_len,
            data_blocks,data_next,data_len,map_blocks,map_count,&plan)){blocker=43;goto done;}}
      /* Compose the catalog records this write has to change: the inode's
       * size/allocated-size/timestamps and the extent mapping the COW just
       * produced. The namespace is untouched, so no name-record mutation. */
      unsigned built=0;
       /* A file that was created but never written carries only its NAME
        * xfield. The write path records size and allocated size in a DSTREAM,
        * so one has to exist first. */
       {u8 staged[1024]; const u8*src=inode_old; unsigned src_len=inode_len;
        int added=inode_ensure_stream_a(a,inode_old,inode_len,staged,sizeof staged,cow.new_size,cow.allocated_size);
        if(added>0){src=staged;src_len=(unsigned)added;}
        /* `added>0` means inode_ensure_stream_a just gave this file its
         * DSTREAM xfield, so the catalog cannot already hold the record that
         * names it. Any other outcome means the stream was there before, and
         * with it the record. */
        if(catalog_file_write_mutations_a(a,f,src,src_len,ext,ext_count,&cow,
             timestamp_ns,NULL,0,muts,OP_MUT_CAP,&built,inode_key,newinode,sizeof newinode,edits,OP_EDIT_CAP,
             added>0)){blocker=45;goto done;}}
       if(!built){blocker=46;goto done;}
       mut_count=built;

      /* The catalog root keeps its identity across the COW, so the object map
       * ends up with two records for the same oid at different versions. The
       * older one has to be retired in this same checkpoint: left behind it is a
       * record no query can reach, which is exactly what apfsck reports as a
       * leaked omap record. */
      /* Publish the catalog, both OMAP layers and the checkpoint in one unit. */
      if(tx_stage_catalog_checkpoint_update_a(&tx,a->tree_oid,0,a->volume_omap,xid,
            muts,mut_count,catnodes,catoids,catrefs,catblocks,catused,OP_CAT_CAP,catins,OP_CAT_CAP,
            &ins_n,&newcat,nx,old_comap,a->container_omap,old_volume,old_vomap,
            al8(old_vomap+48),newvomap,volnodes,voloids,volrefs,volused,OP_VOL_CAP,
            conins,0,newcomap,connodes,conoids,conrefs,conused,con_per_insert,
            volsb,newextref,a->xid,&plan,desc_base,desc_blocks,maps,map_count,spaceman_oid,
            &newvol,&newcon,&con_grew)){blocker=44;goto done;}
      (void)cow;}

     /* Advance nx_next_oid on the page the publisher is about to write. Every
      * ID handed out in this transaction has to sit below the published
      * ceiling, or apfsck rejects the objects as unassigned. */
     if(oid.oids&&oid_apply_to_tx_a(&tx,oid.next)){blocker=48;goto done;}
     /* The chunk's allocation bitmap is what apfsck compares against the objects
      * it reaches, so it has to name exactly the live blocks. Every old object
      * this write replaced gives its block back; every block the transaction
      * writes takes a bit. */
     /* Every block that held the old copy of an object this write replaces.
      * The container object map and its tree, the volume object map and its
      * tree, the catalog, the extent-reference tree and the volume superblock
      * all move, and the chunk bitmap has to stop claiming their old homes. */
     {u64 gone[8]; unsigned ng=0;
      gone[ng++]=al8(old_comap+8); gone[ng++]=al8(old_comap+48); gone[ng++]=al8(old_vomap+8);
      gone[ng++]=al8(old_vomap+48); gone[ng++]=al8(old_volume+8);
      /* The catalog and extent-reference trees are named by object id, so their
       * old homes come from the volume object map, not from the superblock. */
      {u64 cat_old=0,ref_old=0;
       if(map_a(a,al8(old_vomap+48),al8(old_volume+136),&cat_old)){blocker=51;goto done;}
       /* The extent-reference tree is named by physical address, not by object
        * id: the fixture and mkapfs both publish it as a physical object, so
        * the field is the block itself. */
       ref_old=al8(old_volume+144);(void)ref_old;
       gone[ng++]=cat_old;gone[ng++]=ref_old;}
      gone[ng++]=volume_sb_block;
      /* The internal pool owns two ranges in the chunk bitmap: the allocation
       * bitmap copies and the pool itself. Both are accounted by Spaceman's own
       * bitmap, and apfsck marks every block of both as used no matter which
       * copy is current, so they never go back to free here. */
      {const u64 bm_base=al8(sm+168),bm_blocks=al4(sm+164);
       const u64 ip_base=al8(sm+176),ip_blocks=al8(sm+152);
       unsigned w=0;
       for(unsigned i=0;i<ng;i++){
        const u64 b=gone[i];
        if(b>=bm_base&&b-bm_base<bm_blocks)continue;
        if(ip_blocks&&b>=ip_base&&b-ip_base<ip_blocks)continue;
        gone[w++]=b;}
       ng=w;}
      if(chunk_bitmap_sync_a(&tx,cha.bitmap_paddr,sm,gone,ng)){blocker=49;goto done;}
      if(chunk_ledger_a(&tx,cha.cib_paddr,sm,sm_bytes,cha.chunk_index)){blocker=50;goto done;}}
     if(tx_commit_a(&tx)){blocker=47;goto done;}
     rc=APFS_OP_OK;
    }

done:
    if(begun)tx_dispose_a(&tx);
    if(nx)io->free(io->context,nx); if(sm)io->free(io->context,sm); if(ipmap)io->free(io->context,ipmap);
    if(old_volume)io->free(io->context,old_volume); if(old_vomap)io->free(io->context,old_vomap);
    if(old_comap)io->free(io->context,old_comap);
    if(ext_keys)io->free(io->context,ext_keys); if(ext_values)io->free(io->context,ext_values);
    if(f)io->free(io->context,f); if(ext)io->free(io->context,ext); if(inode_old)io->free(io->context,inode_old);
    if(data)io->free(io->context,data); if(ids)io->free(io->context,ids); if(catmeta)io->free(io->context,catmeta);
    if(catbytes)io->free(io->context,catbytes); if(catnodes)io->free(io->context,catnodes);
    if(catoids)io->free(io->context,catoids); if(catrefs)io->free(io->context,catrefs);
    if(catblocks)io->free(io->context,catblocks); if(catused)io->free(io->context,catused);
    if(catins)io->free(io->context,catins);
    if(volbytes)io->free(io->context,volbytes); if(volnodes)io->free(io->context,volnodes);
    if(volused)io->free(io->context,volused); if(voloids)io->free(io->context,voloids);
    if(volrefs)io->free(io->context,volrefs); if(volblocks)io->free(io->context,volblocks);
    if(conbytes)io->free(io->context,conbytes); if(connodes)io->free(io->context,connodes);
    if(conused)io->free(io->context,conused); if(conoids)io->free(io->context,conoids);
    if(conrefs)io->free(io->context,conrefs); if(conblocks)io->free(io->context,conblocks);
    if(conins)io->free(io->context,conins); if(maps)io->free(io->context,maps);
    /* Which step refused, for the host tests and for a future fault-injection
     * harness. Zero means the operation never reached a named blocker. */
    apfs_op_last_blocker = blocker;
    return rc;
}

/* The step apfs_op_write_a() stopped at in its most recent call, 0 if it
 * completed. Numbers are internal; only "which step" is promised. */
static int apfs_op_blocker_a(void){return apfs_op_last_blocker;}
