/* SPDX-License-Identifier: MIT
 * APFS container creation: `apfs_format_volume()`.
 *
 * Produces a structurally valid APFS v2 container from nothing: checkpoint
 * areas, space manager with an internal-pool bitmap, main-device chunk-info
 * block and allocation bitmap, container and volume object maps, and a catalog
 * holding the two special directories with one empty file.
 *
 * The on-disk layout is not invented here. It is the layout `tests/make-apfs-write-
 * fixture.py` emits, which is in turn mkapfs's layout for an 8 MiB container and
 * is verified by `apfsck -cuw` and `fsapfsinfo`. The C code follows that
 * specification field for field, so a formatted container and the certified
 * fixture are the same image.
 *
 * All I/O goes through ForeignIo (512-byte sectors). Nothing here touches a
 * device the caller did not explicitly hand over, and the caller must pass a
 * range it has already proven to be a free partition.
 */
#include "foreign_volume.h"
#include "abi.h"

#define AF_BLOCK 4096u
#define AF_MIN_BLOCKS 2048u          /* 8 MiB, the smallest container we certify */
#define AF_XID 1ull

/* Apple File System Reference, object types. */
#define AF_T_NXSB 0x1
#define AF_T_BTREE 0x2
#define AF_T_SPACEMAN 0x5
#define AF_T_CIB 0x7
#define AF_T_FREE_QUEUE 0x9
#define AF_T_OMAP 0xB
#define AF_T_CKPT_MAP 0xC
#define AF_T_FS 0xD
#define AF_T_FSTREE 0xE
#define AF_T_BLOCKREF 0xF
#define AF_T_SNAPMETA 0x10
#define AF_T_REAPER 0x11
#define AF_PHYSICAL 0x40000000u
#define AF_EPHEMERAL 0x80000000u

#define AF_ROOT_INO 2ull
#define AF_PRIV_INO 3ull
#define AF_ROOT_PARENT 1ull
#define AF_FILE_INO 16ull           /* 4 and 5 are reserved by APFS */
#define AF_NX_OID 1ull
#define AF_SPACEMAN_OID 0x400ull
#define AF_REAPER_OID 0x401ull
#define AF_VOL_OID 0x402ull
#define AF_CAT_ROOT_OID 0x403ull
#define AF_IP_FQ_OID 0x404ull
#define AF_MAIN_FQ_OID 0x405ull

/* Layout for the certified 8 MiB geometry. */
#define AF_DESC_BASE 1u
#define AF_DESC_BLOCKS 8u
#define AF_DATA_BASE 9u
#define AF_DATA_BLOCKS 52u
#define AF_CPOINT_END (AF_DATA_BASE + AF_DATA_BLOCKS)     /* 61 */
#define AF_MAIN_OMAP_B (AF_CPOINT_END + 0)
#define AF_MAIN_OMAP_ROOT_B (AF_CPOINT_END + 1)
#define AF_VOL_B (AF_CPOINT_END + 2)
#define AF_VOL_OMAP_B (AF_CPOINT_END + 3)
#define AF_VOL_OMAP_ROOT_B (AF_CPOINT_END + 4)
#define AF_CAT_ROOT_B (AF_CPOINT_END + 5)
#define AF_EXTREF_B (AF_CPOINT_END + 6)
#define AF_SNAPMETA_B (AF_CPOINT_END + 7)
#define AF_IP_BMAP_B 71u
#define AF_IP_BMAP_BLOCKS 16u
#define AF_IP_BASE 87u
#define AF_IP_BLOCK_COUNT 6u
#define AF_CHUNK_BITMAP AF_IP_BASE
#define AF_CIB_B (AF_IP_BASE + 1)
#define AF_REAPER_B AF_DATA_BASE
#define AF_SPACEMAN_B (AF_DATA_BASE + 1)
#define AF_IP_FQ_B (AF_DATA_BASE + 2)
#define AF_MAIN_FQ_B (AF_DATA_BASE + 3)
#define AF_FIRST_FREE 93ull

static void af_aw16(u8*p,u16 v){p[0]=v;p[1]=v>>8;}
static void af_aw32(u8*p,u32 v){af_aw16(p,v);af_aw16(p+2,v>>16);}
static void af_aw64(u8*p,u64 v){af_aw32(p,v);af_aw32(p+4,v>>32);}

/* Fletcher-64 over a whole block, with the checksum field taken as zero.
 * Only the form apfsprogs and libfsapfs implement; see the certification doc. */
static u64 af_fletcher64(const u8*b,unsigned n){
 const u64 m=0xffffffffull;u64 s1=0,s2=0;unsigned w=n/4;
 for(unsigned j=2;j<w;j++){s1=(s1+((u32)b[j*4]|(u32)b[j*4+1]<<8|(u32)b[j*4+2]<<16|(u32)b[j*4+3]<<24))%m;
  s2=(s2+(u64)(w-j)*((u32)b[j*4]|(u32)b[j*4+1]<<8|(u32)b[j*4+2]<<16|(u32)b[j*4+3]<<24))%m;}
 u32 c1=(u32)((m-(s1+s2)%m)%m),c2=(u32)((m-(s1+c1)%m)%m);
 return (u64)c2<<32|c1;
}

/* Block buffer. Sized for AF_BLOCK; the formatter always emits this geometry. */
typedef struct {u8*b;unsigned n;} AfBlk;

static void af_obj(AfBlk*b,u64 oid,u32 otype,u32 subtype){
 af_aw64(b->b+8,oid);af_aw64(b->b+16,AF_XID);af_aw32(b->b+24,otype);af_aw32(b->b+28,subtype);
}
static void af_seal(const AfBlk*b){af_aw64(b->b,af_fletcher64(b->b,b->n));}

/* One root+leaf b-tree node. Offsets verified against apfsck's node_locate_data:
 *   toc  = 0x38 + btn_table_space.off
 *   key  = toc + btn_table_space.len
 *   free = key + btn_free_space.off
 *   data = free + btn_free_space.len                                       */
typedef struct {const u8*k;unsigned kn;const u8*v;unsigned vn;} AfRec;

static int af_btree(AfBlk*b,u64 oid,u32 otype,u32 subtype,const AfRec*r,unsigned n,
                    u32 info_flags,unsigned key_sz,unsigned val_sz,int fixed){
 if(b->n!=AF_BLOCK)return -1;
 af_obj(b,oid,otype,subtype);
 unsigned flags=0x1u|0x2u|(fixed?0x4u:0u);          /* ROOT|LEAF|FIXED_KV_SIZE */
 unsigned stride=fixed?4u:8u,toc_len;
 if(fixed)toc_len=((AF_BLOCK-0x38)/(key_sz+val_sz+4))*4;else toc_len=(n>16?n:16)*stride;
 unsigned key_base=0x38+toc_len,info_at=AF_BLOCK-40,total_v=0,total_k=0;
 for(unsigned j=0;j<n;j++){total_v+=r[j].vn;total_k+=r[j].kn;}
 if(total_k>key_base||total_v>info_at||key_base+total_k>info_at-total_v)return -1;
 unsigned free_len=(info_at-total_v)-(key_base+total_k);
 unsigned kp=key_base,vp=info_at-total_v;
 for(unsigned j=0;j<n;j++){
  for(unsigned z=0;z<r[j].kn;z++)b->b[kp+z]=r[j].k[z];
  for(unsigned z=0;z<r[j].vn;z++)b->b[vp+z]=r[j].v[z];
  if(fixed)af_aw16(b->b+(0x38 + j*4),(u16)(kp-key_base)),af_aw16(b->b+(0x3A + j*4),(u16)(info_at-vp));   /* backwards from area end */
  else{af_aw16(b->b+0x38 + j*8,(u16)(kp-key_base));af_aw16(b->b+0x3A + j*8,(u16)(r[j].kn));
       af_aw16(b->b+0x3C + j*8,(u16)(info_at-vp));   /* backwards from area end */af_aw16(b->b+0x3E + j*8,(u16)(r[j].vn));}
  kp+=r[j].kn;vp+=r[j].vn;
 }
 af_aw16(b->b+0x20,(u16)flags);af_aw16(b->b+0x22,0);af_aw32(b->b+0x24,n);
 af_aw16(b->b+0x28,0);af_aw16(b->b+0x2A,(u16)toc_len);
 af_aw16(b->b+0x2C,(u16)total_k);af_aw16(b->b+0x2E,(u16)free_len);
 af_aw16(b->b+0x30,0xFFFF);af_aw16(b->b+0x32,0);af_aw16(b->b+0x34,0xFFFF);af_aw16(b->b+0x36,0);
 af_aw32(b->b+info_at,info_flags);af_aw32(b->b+info_at+4,AF_BLOCK);
 af_aw32(b->b+info_at+8,key_sz);af_aw32(b->b+info_at+12,val_sz);
 unsigned mk=key_sz,mv=val_sz;
 for(unsigned j=0;j<n;j++){if(r[j].kn>mk)mk=r[j].kn;if(r[j].vn>mv)mv=r[j].vn;}
 af_aw32(b->b+info_at+16,mk);af_aw32(b->b+info_at+20,mv);
 af_aw64(b->b+info_at+24,n);af_aw64(b->b+info_at+32,1);
 af_seal(b);return 0;
}

static void af_omap(AfBlk*b,u64 oid,u32 flags,u64 tree_oid){
 af_obj(b,oid,AF_PHYSICAL|AF_T_OMAP,0);
 af_aw32(b->b+0x20,flags);af_aw32(b->b+0x24,0);
 af_aw32(b->b+0x28,AF_PHYSICAL|AF_T_BTREE);af_aw32(b->b+0x2C,AF_PHYSICAL|AF_T_BTREE);
 af_aw64(b->b+0x30,tree_oid);af_aw64(b->b+0x38,0);af_aw64(b->b+0x40,0);
 af_seal(b);
}

static void af_nxsb(AfBlk*b,u64 blocks){
 af_obj(b,AF_NX_OID,AF_EPHEMERAL|AF_T_NXSB,0);
 b->b[0x20]='N';b->b[0x21]='X';b->b[0x22]='S';b->b[0x23]='B';
 af_aw32(b->b+0x24,AF_BLOCK);af_aw64(b->b+0x28,blocks);
 af_aw64(b->b+0x40,0x2);                               /* incompat: VERSION2 */
 for(unsigned j=0;j<16;j++)b->b[0x48 + j]=(u8)j;         /* nx_uuid */
 af_aw64(b->b+0x58,0x464);af_aw64(b->b+0x60,AF_XID+1); /* next_oid, next_xid */
 af_aw32(b->b+0x68,AF_DESC_BLOCKS);af_aw32(b->b+0x6C,AF_DATA_BLOCKS);
 af_aw64(b->b+0x70,AF_DESC_BASE);af_aw64(b->b+0x78,AF_DATA_BASE);
 af_aw32(b->b+0x80,2);af_aw32(b->b+0x84,4);            /* desc_next, data_next */
 af_aw32(b->b+0x88,0);af_aw32(b->b+0x8C,2);            /* desc_index, desc_len */
 af_aw32(b->b+0x90,0);af_aw32(b->b+0x94,4);            /* data_index, data_len */
 af_aw64(b->b+0x98,AF_SPACEMAN_OID);af_aw64(b->b+0xA0,AF_MAIN_OMAP_B);
 af_aw64(b->b+0xA8,AF_REAPER_OID);
 af_aw32(b->b+0xB4,1);af_aw64(b->b+0xB8,AF_VOL_OID);   /* max_file_systems, fs_oid[0] */
 {unsigned eb=1+(blocks-1)/4544;if(eb==2)eb=3;
  af_aw64(b->b+0x520,(u64)eb<<32|4ull<<16|1ull);}
 af_seal(b);
}

/* Inode value with the mandatory NAME xfield. `mode` decides the union at 0x38. */
static unsigned af_inode_val(u8*out,unsigned cap,u64 ino,u32 mode,const char*name,u64 parent,u64 nlink,u64 nchildren){
 unsigned nl=0;while(name[nl])nl++;
 unsigned nbytes=nl+1,padded=(nbytes+7)&~7u,body=padded;
 unsigned total=0x5C+4+1*4+padded;   /* blob header + descriptor + aligned payload area */
 if(total>cap||body>65535)return 0;
 for(unsigned j=0;j<cap;j++)out[j]=0;   /* rec[] is reused; clear the tail */
 u8*h=out;
 af_aw64(h+0x00,parent);af_aw64(h+0x08,ino);
 af_aw64(h+0x30,0x8000);                              /* internal_flags: NO_RSRC_FORK */
 af_aw32(h+0x38,(u32)((mode&0040000)?nchildren:nlink));
 af_aw16(h+0x50,(u16)(mode&0177777));
 u8*x=out+0x5C;
 /* xf_used_data is the total length of the xfield payloads, each aligned to
  * eight bytes. apfsck compares it against everything past the descriptor
  * table, so it must be computed from the descriptors, not guessed. */
 af_aw16(x+0x00,1);af_aw16(x+0x02,(u16)padded);  /* aligned payload total */
 x[0x04]=4;x[0x05]=0x02;af_aw16(x+0x06,(u16)nbytes);  /* NAME: real length */
 for(unsigned j=0;j<nbytes;j++)x[0x08 + j]=(u8)name[j];
 return total;
}

/* Empty regular-file inode: the NAME xfield only.
 *
 * A zero-length file carries no DSTREAM and no extent records. apfsck builds its
 * dstream table from physical extent records, so a DSTREAM xfield with no extent
 * behind it reports "missing reference count"; the certified fixture avoids the
 * field entirely for the same reason. */
static unsigned af_file_inode_val(u8*out,unsigned cap,u64 ino,const char*name,u64 size){
 unsigned nl=0;while(name[nl])nl++;
 unsigned nbytes=nl+1,padded=(nbytes+7)&~7u;
 unsigned total=0x5C+4+1*4+padded;      /* header + blob header + descriptor + payload */
 if(total>cap||padded>65535||size)return 0;          /* zero-length only */
 for(unsigned j=0;j<cap;j++)out[j]=0;
 u8*h=out;
 af_aw64(h+0x00,AF_ROOT_INO);af_aw64(h+0x08,ino);
 af_aw64(h+0x30,0x8000);                              /* NO_RSRC_FORK */
 af_aw32(h+0x38,1);                                   /* nlink */
 af_aw16(h+0x50,0100644);
 u8*x=out+0x5C;
 af_aw16(x+0x00,1);af_aw16(x+0x02,(u16)padded);
 x[0x04]=4;x[0x05]=0x02;af_aw16(x+0x06,(u16)nbytes);
 for(unsigned j=0;j<nbytes;j++)x[0x08+j]=(u8)name[j];
 return total;
}

static void af_cat_key(u8*o,u64 oid,u32 rtype){af_aw64(o,oid|(u64)rtype<<60);}
static unsigned af_dentry_key(u8*o,u64 parent,const char*name){
 af_cat_key(o,parent,9);unsigned nl=0;while(name[nl])nl++;
 af_aw16(o+8,(u16)(nl+1));
 for(unsigned j=0;j<=nl;j++)o[10+j]=(u8)name[j];
 return 10+nl+1;
}
static unsigned af_dentry_val(u8*o,u64 ino,u16 flags){
 af_aw64(o,ino);af_aw64(o+8,0);af_aw16(o+16,flags);return 18;
}

/* Catalog ordering: by (oid, record type), then by name for dentries. apfsck
 * requires strictly increasing keys, so the root leaf must be sorted. */
typedef struct {u8 k[80],v[200];unsigned kn,vn;u64 oid;u32 rt;} AfCat;

static int af_cat_before(const AfCat*a,const AfCat*b){
 if(a->oid!=b->oid)return a->oid<b->oid;
 if(a->rt!=b->rt)return a->rt<b->rt;
 if(a->rt==9){unsigned n=a->kn<b->kn?a->kn:b->kn;
  for(unsigned j=10;j<n;j++)if(a->k[j]!=b->k[j])return a->k[j]<b->k[j];}
 return a->kn<b->kn;
}

/* Format one APFS v2 container into `io`, which the caller guarantees covers at
 * least AF_MIN_BLOCKS 4 KiB blocks. Volume name is `label` (bounded to 255). */
int apfs_format_volume(ForeignIo*io,const char*label){
 if(!io||!io->write||!io->flush||io->logical_bytes!=512||!label)return FOREIGN_READ_ONLY;
 /* The formatter allocates its block buffer through the caller's allocator and
  * reads nothing back, so a caller without one cannot be served. */
 if(!io->alloc||!io->free)return FOREIGN_READ_ONLY;
 unsigned ll=0;while(label[ll])ll++;
 if(!ll||ll>255)return FOREIGN_INVALID;
 if(io->sectors<AF_MIN_BLOCKS*(AF_BLOCK/512))return FOREIGN_TOO_LARGE;

 const u64 blocks=AF_MIN_BLOCKS,bs=AF_BLOCK;
 u8*blk=io->alloc(io->context,bs);
 if(!blk)return FOREIGN_IO;
 #define AF_FREE() do{io->free(io->context,blk);}while(0)

 /* A single zero block is reused for every block we fully overwrite. */
 unsigned z;for(z=0;z<bs;z++)blk[z]=0;
 #define AF_ZERO_ALL() do{for(z=0;z<bs;z++)blk[z]=0;}while(0)
 #define AF_PUT(bno) do{if(io->write(io->context,(u64)(bno)*(bs/512),bs/512,blk)){AF_FREE();return FOREIGN_IO;}}while(0)

 AfBlk b={blk,(unsigned)bs};
 AfCat rec[8];unsigned nrec=0;

 /* ---- reaper (ephemeral) ---- */
 AF_ZERO_ALL();af_obj(&b,AF_REAPER_OID,AF_EPHEMERAL|AF_T_REAPER,0);
 af_aw64(blk+0x20,1);af_aw32(blk+0x40,1);af_aw32(blk+0x6C,bs-0x70);
 af_seal(&b);AF_PUT(AF_REAPER_B);

 /* ---- space manager (ephemeral) ---- */
 AF_ZERO_ALL();af_obj(&b,AF_SPACEMAN_OID,AF_EPHEMERAL|AF_T_SPACEMAN,0);
 af_aw32(blk+0x20,bs);af_aw32(blk+0x24,0x8000);af_aw32(blk+0x28,0x7E);af_aw32(blk+0x2C,0x1FB);
 {const u64 used=69u+AF_IP_BMAP_BLOCKS+AF_IP_BLOCK_COUNT;   /* 0..68 plus 71..92 */
  af_aw64(blk+0x30,blocks);af_aw64(blk+0x38,1);af_aw64(blk+0x40,1);af_aw64(blk+0x48,0);
  af_aw64(blk+0x48,blocks-used);af_aw32(blk+0x50,0x180);af_aw32(blk+0x54,0);af_aw64(blk+0x58,0);}
 af_aw32(blk+0x90,0);af_aw32(blk+0x94,16);   /* sm_flags, ip_bm_tx_multiplier */
 af_aw64(blk+0x98,AF_IP_BLOCK_COUNT);
 af_aw32(blk+0xA0,1);af_aw32(blk+0xA4,AF_IP_BMAP_BLOCKS);
 af_aw64(blk+0xA8,AF_IP_BMAP_B);af_aw64(blk+0xB0,AF_IP_BASE);
 af_aw64(blk+0xC8,0);af_aw64(blk+0xD0,AF_IP_FQ_OID);af_aw64(blk+0xD8,0);af_aw16(blk+0xE0,1);
 af_aw64(blk+0xF0,0);af_aw64(blk+0xF8,AF_MAIN_FQ_OID);af_aw64(blk+0x100,0);af_aw16(blk+0x108,1);
 af_aw16(blk+0x140,1);af_aw16(blk+0x142,15);af_aw32(blk+0x144,336);
 af_aw32(blk+0x148,344);af_aw32(blk+0x14C,352);af_aw32(blk+0x150,0);
 af_aw32(blk+0x154,0);af_aw32(blk+0x158,0x520);
 af_aw64(blk+336,AF_XID);af_aw16(blk+344,0);
 /* Bitmap-copy chain: entry 0 (the live bitmap) is invalid, copies 1..14
  * point at their successor, copy 15 terminates. head=1, tail=15. */
 af_aw16(blk+352,0xFFFF);
 for(unsigned j=1;j<AF_IP_BMAP_BLOCKS;j++)
  af_aw16(blk+352+j*2,(u16)(j+1<AF_IP_BMAP_BLOCKS?j+1:0xFFFF));
 af_aw64(blk+0x180,AF_CIB_B);          /* CIB array at sm_addr_offset */
 af_seal(&b);AF_PUT(AF_SPACEMAN_B);

 /* ---- free-queue b-trees (empty, fixed, ephemeral) ---- */
 AF_ZERO_ALL();
 if(af_btree(&b,AF_IP_FQ_OID,AF_EPHEMERAL|AF_T_BTREE,AF_T_FREE_QUEUE,NULL,0,0xC,16,8,1)){AF_FREE();return FOREIGN_IO;}
 AF_PUT(AF_IP_FQ_B);
 AF_ZERO_ALL();
 if(af_btree(&b,AF_MAIN_FQ_OID,AF_EPHEMERAL|AF_T_BTREE,AF_T_FREE_QUEUE,NULL,0,0xC,16,8,1)){AF_FREE();return FOREIGN_IO;}
 AF_PUT(AF_MAIN_FQ_B);

 /* ---- chunk-info block ---- */
 AF_ZERO_ALL();af_obj(&b,AF_CIB_B,AF_PHYSICAL|AF_T_CIB,0);
 af_aw32(blk+0x20,0);af_aw32(blk+0x24,1);
 af_aw64(blk+0x28,AF_XID);af_aw64(blk+0x30,0);af_aw32(blk+0x38,blocks);
 af_aw32(blk+0x3C,(u32)(blocks-69-AF_IP_BMAP_BLOCKS-AF_IP_BLOCK_COUNT));
 af_aw64(blk+0x40,AF_CHUNK_BITMAP);
 af_seal(&b);AF_PUT(AF_CIB_B);

 /* ---- chunk allocation bitmap (raw, no header, no checksum) ---- */
 AF_ZERO_ALL();
 for(unsigned j=0;j<=AF_CPOINT_END+7;j++)blk[j/8]|=(u8)(1u<<(j%8));
 for(unsigned j=AF_IP_BMAP_B;j<AF_IP_BMAP_B+AF_IP_BMAP_BLOCKS;j++)blk[j/8]|=(u8)(1u<<(j%8));
 for(unsigned j=AF_IP_BASE;j<AF_IP_BASE+AF_IP_BLOCK_COUNT;j++)blk[j/8]|=(u8)(1u<<(j%8));
 AF_PUT(AF_CHUNK_BITMAP);

 /* ---- internal-pool bitmap: chunk bitmap and CIB are live ---- */
 AF_ZERO_ALL();blk[0]=0x03;AF_PUT(AF_IP_BMAP_B);
 AF_ZERO_ALL();AF_PUT(AF_IP_BMAP_B+1);
 for(unsigned j=2;j<AF_IP_BMAP_BLOCKS;j++){AF_ZERO_ALL();AF_PUT(AF_IP_BMAP_B+j);}

 /* ---- container object map -> volume superblock ---- */
 AF_ZERO_ALL();af_omap(&b,AF_MAIN_OMAP_B,0x1,AF_MAIN_OMAP_ROOT_B);AF_PUT(AF_MAIN_OMAP_B);
 AF_ZERO_ALL();
 {u8 k[16],v[16];
  af_aw64(k,AF_VOL_OID);af_aw64(k+8,AF_XID);
  af_aw32(v,0);af_aw32(v+4,bs);af_aw64(v+8,AF_VOL_B);
  AfRec r={k,16,v,16};
  if(af_btree(&b,AF_MAIN_OMAP_ROOT_B,AF_PHYSICAL|AF_T_BTREE,AF_T_OMAP,&r,1,0x10,16,16,1)){AF_FREE();return FOREIGN_IO;}}
 AF_PUT(AF_MAIN_OMAP_ROOT_B);

 /* ---- volume superblock ---- */
 AF_ZERO_ALL();af_obj(&b,AF_VOL_OID,AF_T_FS,0);
 blk[0x20]='A';blk[0x21]='P';blk[0x22]='S';blk[0x23]='B';
 af_aw64(blk+0x28,0x2);                        /* compatible: HARDLINK_MAP_RECORDS */
 for(unsigned j=0;j<16;j++)blk[0xF0 + j]=(u8)j;  /* apfs_vol_uuid */
 af_aw64(blk+0x58,5);                          /* apfs_fs_alloc_count */
 af_aw32(blk+0x74,AF_T_BTREE);
 af_aw32(blk+0x78,AF_PHYSICAL|AF_T_BTREE);af_aw32(blk+0x7C,AF_PHYSICAL|AF_T_BTREE);
 af_aw64(blk+0x80,AF_VOL_OMAP_B);af_aw64(blk+0x88,AF_CAT_ROOT_OID);
 af_aw64(blk+0x90,AF_EXTREF_B);af_aw64(blk+0x98,AF_SNAPMETA_B);
 af_aw64(blk+0xB0,AF_FILE_INO+1);              /* next_obj_id */
 af_aw64(blk+0xB8,1);                          /* apfs_num_files */
 af_aw64(blk+0x108,0x1);                       /* apfs_fs_flags: UNENCRYPTED */
 {static const char id[]="tinymacOS apfs_format_volume";
  for(unsigned j=0;j<sizeof id-1;j++)blk[0x110 + j]=(u8)id[j];}
 af_aw64(blk+0x130,0);af_aw64(blk+0x138,AF_XID);
 af_aw32(blk+0x3C0,3);                         /* next_doc_id */
 for(unsigned j=0;j<ll;j++)blk[0x2C0 + j]=(u8)label[j];
 af_seal(&b);AF_PUT(AF_VOL_B);

 /* ---- volume object map -> catalog root ---- */
 AF_ZERO_ALL();af_omap(&b,AF_VOL_OMAP_B,0x0,AF_VOL_OMAP_ROOT_B);AF_PUT(AF_VOL_OMAP_B);
 AF_ZERO_ALL();
 {u8 k[16],v[16];
  af_aw64(k,AF_CAT_ROOT_OID);af_aw64(k+8,AF_XID);
  af_aw32(v,0);af_aw32(v+4,bs);af_aw64(v+8,AF_CAT_ROOT_B);
  AfRec r={k,16,v,16};
  if(af_btree(&b,AF_VOL_OMAP_ROOT_B,AF_PHYSICAL|AF_T_BTREE,AF_T_OMAP,&r,1,0x10,16,16,1)){AF_FREE();return FOREIGN_IO;}}
 AF_PUT(AF_VOL_OMAP_ROOT_B);

 /* ---- catalog: dentries and inodes for root and private-dir, one empty file ---- */
 {static const char*nm[4]={"root","private-dir","hello.txt",NULL};
  for(unsigned j=0;j<2;j++){
   const char*name=j?"root":"private-dir";u64 ino=j?AF_ROOT_INO:AF_PRIV_INO;
   AfCat*c=&rec[nrec++];
   for(unsigned z=0;z<80;z++)c->k[z]=0;
   c->kn=af_dentry_key(c->k,AF_ROOT_PARENT,name);
   c->vn=af_dentry_val(c->v,ino,0x4);c->oid=AF_ROOT_PARENT;c->rt=9;
  }
  for(unsigned j=0;j<2;j++){
   const char*name=j?"root":"private-dir";u64 ino=j?AF_ROOT_INO:AF_PRIV_INO;
   u64 kids=j?1:0;
   AfCat*c=&rec[nrec++];
   for(unsigned z=0;z<80;z++)c->k[z]=0;
   c->kn=8;af_cat_key(c->k,ino,3);
   c->vn=af_inode_val(c->v,sizeof c->v,ino,(u32)(040000|0755),name,AF_ROOT_PARENT,0,kids);
   if(!c->vn){AF_FREE();return FOREIGN_IO;}
   c->oid=ino;c->rt=3;
  }
  {AfCat*c=&rec[nrec++];
   for(unsigned z=0;z<80;z++)c->k[z]=0;
   c->kn=af_dentry_key(c->k,AF_ROOT_INO,"hello.txt");
   c->vn=af_dentry_val(c->v,AF_FILE_INO,0x8);c->oid=AF_ROOT_INO;c->rt=9;}
  {AfCat*c=&rec[nrec++];
   for(unsigned z=0;z<80;z++)c->k[z]=0;
   c->kn=8;af_cat_key(c->k,AF_FILE_INO,3);
   c->vn=af_file_inode_val(c->v,sizeof c->v,AF_FILE_INO,"hello.txt",0);
   if(!c->vn){AF_FREE();return FOREIGN_IO;}
   c->oid=AF_FILE_INO;c->rt=3;}
  (void)nm;
 }
 /* insertion sort: nrec is at most 4 */
 for(unsigned j=1;j<nrec;j++){AfCat t=rec[j];int k=(int)j-1;
  while(k>=0&&af_cat_before(&t,&rec[k])){rec[k+1]=rec[k];k--;}
  rec[k+1]=t;}
 AF_ZERO_ALL();
 {AfRec r[8];for(unsigned j=0;j<nrec;j++){r[j]=(AfRec){rec[j].k,rec[j].kn,rec[j].v,rec[j].vn};}
  if(af_btree(&b,AF_CAT_ROOT_OID,AF_T_BTREE,AF_T_FSTREE,r,nrec,0x40,0,0,0)){AF_FREE();return FOREIGN_IO;}}
 AF_PUT(AF_CAT_ROOT_B);

 /* ---- empty extent-reference and snapshot-metadata trees ---- */
 AF_ZERO_ALL();
 if(af_btree(&b,AF_EXTREF_B,AF_PHYSICAL|AF_T_BTREE,AF_T_BLOCKREF,NULL,0,0x50,0,0,0)){AF_FREE();return FOREIGN_IO;}
 AF_PUT(AF_EXTREF_B);
 AF_ZERO_ALL();
 if(af_btree(&b,AF_SNAPMETA_B,AF_PHYSICAL|AF_T_BTREE,AF_T_SNAPMETA,NULL,0,0x50,0,0,0)){AF_FREE();return FOREIGN_IO;}
 AF_PUT(AF_SNAPMETA_B);

 /* ---- checkpoint map: mapping order matches physical slot order ---- */
 AF_ZERO_ALL();af_obj(&b,AF_DESC_BASE,AF_PHYSICAL|AF_T_CKPT_MAP,0);
 af_aw32(blk+0x20,0x1);af_aw32(blk+0x24,4);
 {struct{unsigned oid,ptype,paddr;}m[4]={
   {AF_REAPER_OID,AF_T_REAPER,AF_REAPER_B},{AF_SPACEMAN_OID,AF_T_SPACEMAN,AF_SPACEMAN_B},
   {AF_IP_FQ_OID,AF_T_BTREE,AF_IP_FQ_B},{AF_MAIN_FQ_OID,AF_T_BTREE,AF_MAIN_FQ_B}};
  for(unsigned j=0;j<4;j++){
   u8*p=blk+0x28 + j*40;
   af_aw32(p,AF_EPHEMERAL|m[j].ptype);
   af_aw32(p+4,m[j].ptype==AF_T_BTREE?AF_T_FREE_QUEUE:0);
   af_aw32(p+8,bs);af_aw32(p+12,0);af_aw32(p+16,0);af_aw32(p+20,0);
   af_aw64(p+24,m[j].oid);af_aw64(p+32,m[j].paddr);}}
 af_seal(&b);AF_PUT(AF_DESC_BASE);

 /* ---- container superblock: block 0 and its checkpoint copy ---- */
 AF_ZERO_ALL();af_nxsb(&b,blocks);AF_PUT(0);
 AF_ZERO_ALL();af_nxsb(&b,blocks);AF_PUT(AF_DESC_BASE+1);

 if(io->flush(io->context)){AF_FREE();return FOREIGN_IO;}
 AF_FREE();
 return FOREIGN_OK;
 #undef AF_PUT
 #undef AF_ZERO_ALL
 #undef AF_FREE
}
