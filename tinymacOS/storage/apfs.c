/* SPDX-License-Identifier: MIT
 * Original native read-only APFS v2 reader. Numerical layout follows Apple's
 * Apple File System Reference. No Apple binaries, FUSE, libc or host syscalls.
 * Container root exposes real volume labels with stable "Volume N" aliases
 * (one per occupied NX slot), never silently just the first filesystem.
 * Supports normal unencrypted volumes, object maps, directory/inode
 * records, regular data forks, clone stream IDs and explicit sparse extents.
 * Supports fragmented checkpoint-descriptor trees and explicit raw Fusion pairs.
 * Rejects encrypted/rolled
 * volumes and device-file reads. Explicit snapshots use ..snapshots/name.
 * Sealed/noheader metadata and fext reads verify node hashes; this is NOT a
 * trusted/complete seal or file-data verification claim. System/Data firmlinks
 * require a unique UUID volume-group partner; snapshot firmlinks are refused.
 * Resolves volume-contained symlinks through embedded or streamed xattrs.
 * Name comparison uses version-pinned Unicode 9 decomposition/case folding.
 */
#include "foreign_volume.h"
#include "abi.h"
#include "foreign_path.h"
#include "apple_compression.h"
#include "apple_unicode.h"
#include "apfs_hash.h"
#define APFS_VOLUMES 100
#define APFS_DEPTH 32
#define APFS_ID_MASK 0x0fffffffffffffffull
/* `features` holds apfs_incompatible_features (0x38). Two of those bits change
 * the on-disk directory-key format rather than the media, and the read path
 * already honours both: CASE_INSENSITIVE (0x1) and NORMALIZATION_INSENSITIVE
 * (0x8). mkapfs sets CASE_INSENSITIVE by default, so refusing it locked the
 * writer out of every volume a normal formatter produces. Sealed volumes (0x20)
 * and everything else stay refused. */
#define APFS_PREFLIGHT_FEATURES (0x1ULL|0x8ULL)
/* Inode internal flags this profile can round-trip: NO_RSRC_FORK (0x8000) and
 * MAINTAIN_DIR_STATS (0x0002), both written by mkapfs on freshly formatted
 * directories. Compression, sparse files, clones and purgeable state are not
 * part of the profile and stay rejected. */
#define APFS_PREFLIGHT_INODE_FLAGS (0x00000002ULL | 0x00008000ULL)
#define APFS_OBJECT_VIRTUAL 0x00000000u
#define APFS_OBJECT_PHYSICAL 0x40000000u
/* Object header subtypes for the trees this code touches; the extent-reference
 * tree is a block-reference tree. */
#define APFS_OBJ_SUBTYPE_BTREE 0x0eu
#define APFS_OBJ_SUBTYPE_BLOCKREF 0x0fu
/* Catalog key type nibble; the physical extent-reference tree stores only
 * records of this one type. */
#define APFS_TYPE_EXTENT 2u
/* Object map value flag that retires a superseded mapping. */
#define APFS_OMAP_VAL_DELETED 1u
#define APFS_OBJECT_EPHEMERAL 0x80000000u
#define APFS_OBJECT_STORAGE_MASK (APFS_OBJECT_PHYSICAL|APFS_OBJECT_EPHEMERAL)
/* apfs_inode_val.internal_flags bits that make a file ineligible for the write
 * path. 0x8000 (INCOMPLETE) is the ordinary state of a file whose DSTREAM has
 * not been created yet, so writing to it is exactly what grows the file; the
 * bits below are the ones that change what the file *is*. */
#define APFS_INODE_REFUSED_FLAGS (0x00000001u|0x00000004u|0x00000008u|0x00000010u|0x00000020u|0x00000040u|0x00000080u|0x00000100u|0x00010000u)
static u16 al2(const u8*p){return p[0]|(u16)p[1]<<8;}
static u32 al4(const u8*p){return al2(p)|(u32)al2(p+2)<<16;}
static u64 al8(const u8*p){return al4(p)|(u64)al4(p+4)<<32;}
typedef struct {const u8*k,*v;unsigned kn,vn;} ARecord;
typedef struct {u8*b;unsigned flags,level,n,toc,keybase,valbase,keysize,valsize;} ANode;
typedef struct {ForeignIo*io;u32 block;u64 blocks,xid,container_omap,volume_omap,root;u64 fs_oid[APFS_VOLUMES];u64 tree_oid,features,container_xid,extref,snap_meta,fext,snapshot_xid;u32 optional;unsigned role,hash_type,hash_size;u8 group[16],uuid[16],root_hash[64];u64 fusion_tree;int fusion;int physical,sealed,fext_physical,snap_physical,snapshot_catalog;} Apfs;
typedef struct {u64 id,stream,size,flags;unsigned mode,bsd;int dir,special,symlink,resource;} AFile;
static int arange(u64 at,u64 n,u64 limit){return at<=limit&&n<=limit-at;}
#define APFS_TIER2_BYTES 0x4000000000000000ull
static int physical_range_a(Apfs*a,u64 p,u64 count){
 u64 marker=APFS_TIER2_BYTES/a->block;
 if(p<marker)return arange(p,count,a->blocks);
 return a->fusion&&p>=marker&&arange(p-marker,count,(a->io->sectors-APFS_TIER2_BYTES/512)/(a->block/512));
}
static int fusion_lookup_a(Apfs*,u64,u64*,u64*);
static int raw_bytes_a(Apfs*a,u64 at,void*p,size_t n){
 if(!physical_range_a(a,at/a->block,n/a->block+((at%a->block+n%a->block+a->block-1)/a->block)))return -1;
 while(n){unsigned part=at%512,take=MIN((u64)n,512-part);u8 b[512];
  if(!part&&n>=512){unsigned blocks=MIN((u64)128,n/512);take=blocks*512;if(a->io->read(a->io->context,at/512,blocks,p))return -1;}
  else{if(a->io->read(a->io->context,at/512,1,b))return -1;memcpy(p,b+part,take);}
  at+=take;p=(u8*)p+take;n-=take;
 }return 0;
}
static int abytes(Apfs*a,u64 at,void*p,size_t n){
 if(!a->fusion||at<APFS_TIER2_BYTES)return raw_bytes_a(a,at,p,n);
 if(!physical_range_a(a,at/a->block,n/a->block+((at%a->block+n%a->block+a->block-1)/a->block)))return -1;
 while(n){u64 block=at/a->block,mapped=block,span=1;unsigned part=at%a->block;if(fusion_lookup_a(a,block,&mapped,&span))return -1;
  size_t take=MIN((u64)n,span*a->block-part);if(!take||raw_bytes_a(a,mapped*a->block+part,p,take))return -1;
  at+=take;p=(u8*)p+take;n-=take;
 }return 0;
}
static int checksum_a(const u8*b,unsigned n){
 const u64 mod=0xffffffffull;u64 s1=0,s2=0;
 for(unsigned j=8;j<n;j+=4){s1=(s1+al4(b+j))%mod;s2=(s2+s1)%mod;}
 u32 lo=mod-(s1+s2)%mod,hi=mod-(s1+lo)%mod;return al4(b)==lo&&al4(b+4)==hi?0:-1;
}
static void aw16(u8*p,u16 v){p[0]=v;p[1]=v>>8;}
static void aw32(u8*p,u32 v){aw16(p,v);aw16(p+2,v>>16);}
static void aw64(u8*p,u64 v){aw32(p,v);aw32(p+4,v>>32);}
static void checksum_set_a(u8*b,unsigned n){
 const u64 mod=0xffffffffull;u64 s1=0,s2=0;
 for(unsigned j=8;j<n;j+=4){s1=(s1+al4(b+j))%mod;s2=(s2+s1)%mod;}
 aw32(b,(u32)(mod-(s1+s2)%mod));aw32(b+4,(u32)(mod-(s1+al4(b))%mod));
}
typedef struct {const u8*k,*v;unsigned kn,vn;} AWriteRecord;
/* Build one checksummed APFS B-tree node. The caller supplies records already
 * sorted by the tree's APFS-specific comparator. This primitive never writes
 * through ForeignIo; it is the serialization layer for the later COW editor. */
static int btree_node_build_a(u8*b,unsigned block,u64 oid,u64 xid,unsigned subtype,unsigned storage,
 int root,unsigned level,int fixed,unsigned keysize,unsigned valsize,u32 info_flags,
 u64 node_count,const AWriteRecord*items,unsigned count){
 if(!b||block<4096||block>65536||(block&(block-1))||!oid||!xid||level>=APFS_DEPTH||!items||!count||count>65535)return -1;
 unsigned stride=fixed?4:8,toc=56,tocbytes;
 if(count>65535/stride)return -1;tocbytes=count*stride;
 /* A tree whose keys and values have fixed sizes preallocates its entire table
  * of contents for the object type, and apfsck (node_min_table_size) rejects
  * any other length for such a node -- it only tolerates a growing index for
  * the Spaceman free queue, whose ghost records make the index move. A tree
  * with variable-sized keys and values simply needs room for its records. */
 if(fixed){
  unsigned per=keysize+valsize+4;
  if(!per||!keysize||!valsize)return -1;
  unsigned cap=(block-56)/per;
  if(!cap||count>cap)return -1;
  tocbytes=cap*4;
 }
 unsigned valbase=block-(root?40:0),keybase=toc+tocbytes;if(keybase>valbase)return -1;
 unsigned key_at=keybase;u64 val_bytes=0;unsigned maxkey=0,maxval=0;
 for(unsigned j=0;j<count;j++){
  const AWriteRecord*r=items+j;if(!r->k||!r->v||!r->kn||!r->vn||r->kn>65535||r->vn>65535)return -1;
  unsigned expect=fixed?keysize:0,ve=(fixed?(level?8:valsize):0);
  if((fixed&&(!expect||r->kn!=expect))||(fixed&&(!ve||r->vn!=ve)))return -1;
  if(key_at>valbase||r->kn>valbase-key_at)return -1;key_at+=r->kn;val_bytes+=r->vn;
  maxkey=MAX(maxkey,r->kn);maxval=MAX(maxval,r->vn);
 }
 if(val_bytes>valbase||key_at>valbase-val_bytes)return -1;
 /* Nodes are laid out header, table, keys, free gap, values, footer; the two
  * nloc fields carry the splits as offsets relative to the area that precedes
  * them: table_space is measured from the header, free_space from the first
  * key. apfsck walks exactly this arithmetic, so a zero free_space would make
  * it read values from the key area. */
 unsigned keybytes=key_at-keybase,data_at=valbase-val_bytes;
 if(keybytes>65535||data_at<keybase+keybytes||data_at-(keybase+keybytes)>65535)return -1;
 /* The storage class is not implied by the tree: the catalog and the OMAPs are
  * virtual trees reached through an object map, the free queue and the
  * extent-ref tree are physical, and a node rebuilt from an existing one must
  * keep whichever class it had. apfsck checks it explicitly. */
 memset(b,0,block);aw64(b+8,oid);aw64(b+16,xid);aw32(b+24,storage|(root?2u:3u));aw32(b+28,subtype);
 u16 flags=(root?1:0)|(level==0?2:0)|(fixed?4:0);aw16(b+32,flags);aw16(b+34,level);aw32(b+36,count);
 aw16(b+40,0);aw16(b+42,tocbytes);aw16(b+44,keybytes);aw16(b+46,data_at-(keybase+keybytes));
 /* btn_key_free_list / btn_val_free_list: an empty list is spelled with the
  * invalid offset, not with zero. apfsck walks the list until it reads that
  * terminator, so zero leaves it believing offset 0 is a real entry. */
 aw16(b+48,(u16)0xffffu);aw16(b+50,0);aw16(b+52,(u16)0xffffu);aw16(b+54,0);
 key_at=keybase;unsigned val_at=valbase;
 for(unsigned j=0;j<count;j++){
  const AWriteRecord*r=items+j;val_at-=r->vn;
  if(key_at-keybase>65535||valbase-val_at>65535)return -1;
  memcpy(b+key_at,r->k,r->kn);memcpy(b+val_at,r->v,r->vn);
  u8*t=b+toc+j*stride;aw16(t,key_at-keybase);
  if(fixed){aw16(t+2,valbase-val_at);}else{aw16(t+2,r->kn);aw16(t+4,valbase-val_at);aw16(t+6,r->vn);}
  key_at+=r->kn;
 }
 if(root){
  u8*f=b+block-40;aw32(f,info_flags);aw32(f+4,block);aw32(f+8,fixed?keysize:0);aw32(f+12,fixed?valsize:0);
  aw32(f+16,maxkey);aw32(f+20,maxval);aw64(f+24,count);aw64(f+32,node_count?node_count:1);
 }
 checksum_set_a(b,block);return 0;
}
static int record_a(const ANode*,unsigned,ARecord*);
static int node_fields_a(Apfs*,u8*,ANode*,unsigned,unsigned,int,int,unsigned);
typedef int(*AKeyCompare)(const u8*,unsigned,const u8*,unsigned,void*);
/* Leaf-level COW edit primitive: insert/replace or remove one sorted record,
 * rebuild into a distinct buffer with a newer XID, and fail on split/underflow.
 * Parent-path rewriting and allocator publication are deliberately separate. */
static int btree_leaf_edit_a(Apfs*a,const u8*old,u8*out,u64 oid,u64 xid,int root,
 int fixed,unsigned keysize,unsigned valsize,int remove,const u8*key,unsigned kn,
 const u8*value,unsigned vn,AKeyCompare compare,void*compare_arg){
 if(!a||!old||!out||old==out||!oid||!xid||!key||!kn||!compare||(!remove&&(!value||!vn))||checksum_a(old,a->block)||
    ((al4(old+24)&65535)!=2&&(al4(old+24)&65535)!=3)||!al8(old+16)||xid<=al8(old+16))return -1;
 ANode n;if(node_fields_a(a,(u8*)old,&n,keysize,valsize,root,0,7)||n.level||!!(n.flags&4)!=!!fixed)return -1;
 unsigned capacity=n.n+(remove?0:1);if(capacity>65535)return -1;
 AWriteRecord*rows=a->io->alloc(a->io->context,(size_t)capacity*sizeof *rows);if(!rows)return -1;
 int result=-1,found=-1;
 for(unsigned j=0;j<n.n;j++){
  ARecord r;if(record_a(&n,j,&r))goto done;rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};
  if(j&&compare(rows[j-1].k,rows[j-1].kn,r.k,r.kn,compare_arg)>=0)goto done;
  int c=compare(r.k,r.kn,key,kn,compare_arg);if(c==0){if(found>=0)goto done;found=(int)j;}
 }
 if(remove){if(found<0||n.n==1)goto done;for(unsigned j=found;j+1<n.n;j++)rows[j]=rows[j+1];n.n--;}
 else if(found>=0)rows[found]=(AWriteRecord){key,value,kn,vn};
 else{unsigned at=0;while(at<n.n&&compare(rows[at].k,rows[at].kn,key,kn,compare_arg)<0)at++;
  for(unsigned j=n.n;j>at;j--)rows[j]=rows[j-1];rows[at]=(AWriteRecord){key,value,kn,vn};n.n++;}
 unsigned subtype=al4(old+28),info=root?al4(old+a->block-40):0;u64 nodes=root?al8(old+a->block-8):1;
 result=btree_node_build_a(out,a->block,oid,xid,subtype,al4(old+24)&0xc0000000u,root,0,fixed,keysize,valsize,info,nodes,rows,n.n);
done:a->io->free(a->io->context,rows);return result;
}
/* Split an edited leaf into two non-root COW leaves. The caller reserves both
 * fresh object IDs/references and must propagate the separator through parents.
 * Both output buffers remain untouched unless both serialized nodes validate. */
static int btree_leaf_split_edit_a(Apfs*a,const u8*old,u8*left,u8*right,u64 leftoid,u64 rightoid,u64 xid,
 int root,int fixed,unsigned keysize,unsigned valsize,int remove,const u8*key,unsigned kn,
 const u8*value,unsigned vn,AKeyCompare compare,void*compare_arg){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!old||!left||!right||left==right||left==old||right==old||!leftoid||!rightoid||leftoid==rightoid||!xid||!key||!kn||!compare)return -1;
 if(checksum_a(old,a->block)||((al4(old+24)&65535)!=2&&(al4(old+24)&65535)!=3)||!al8(old+16)||xid<=al8(old+16))return -1;
 ANode n;if(node_fields_a(a,(u8*)old,&n,keysize,valsize,root,0,7)||n.level||!!(n.flags&4)!=!!fixed)return -1;
 unsigned cap=n.n+(remove?0:1);if(cap<2||cap>65535)return -1;AWriteRecord*rows=a->io->alloc(a->io->context,(size_t)cap*sizeof *rows);
 u8*lt=a->io->alloc(a->io->context,a->block),*rt=a->io->alloc(a->io->context,a->block);if(!rows||!lt||!rt){if(rows)a->io->free(a->io->context,rows);if(lt)a->io->free(a->io->context,lt);if(rt)a->io->free(a->io->context,rt);return -1;}
 int result=-1,found=-1;unsigned count=n.n;for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r))goto split_done;rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};if(j&&compare(rows[j-1].k,rows[j-1].kn,r.k,r.kn,compare_arg)>=0)goto split_done;int c=compare(r.k,r.kn,key,kn,compare_arg);if(!c){if(found>=0)goto split_done;found=j;}}
 if(remove){if(found<0||count<=1)goto split_done;for(unsigned j=(unsigned)found;j+1<count;j++)rows[j]=rows[j+1];count--;}
 else if(found>=0)rows[found]=(AWriteRecord){key,value,kn,vn};
 else{unsigned at=0;while(at<count&&compare(rows[at].k,rows[at].kn,key,kn,compare_arg)<0)at++;for(unsigned j=count;j>at;j--)rows[j]=rows[j-1];rows[at]=(AWriteRecord){key,value,kn,vn};count++;}
 {u64 total=0,prefix=0,bestdiff=~(u64)0;unsigned split=0,stride=fixed?4:8,footer=0;
  for(unsigned j=0;j<count;j++){if(!rows[j].k||!rows[j].v||!rows[j].kn||!rows[j].vn)goto split_done;u64 bytes=(u64)rows[j].kn+rows[j].vn;if(bytes>~(u64)0-total)goto split_done;total+=bytes;}
  for(unsigned j=1;j<count;j++){prefix+=(u64)rows[j-1].kn+rows[j-1].vn;u64 ln=56+(u64)j*stride+prefix,rn=56+(u64)(count-j)*stride+(total-prefix);if(ln>a->block-footer||rn>a->block-footer)continue;u64 diff=prefix>(total-prefix)?prefix-(total-prefix):(total-prefix)-prefix;if(diff<bestdiff){bestdiff=diff;split=j;}}
  if(!split)goto split_done;
  u32 subtype=al4(old+28),st=al4(old+24)&0xc0000000u;if(btree_node_build_a(lt,a->block,leftoid,xid,subtype,st,0,0,fixed,keysize,valsize,0,1,rows,split)||
     btree_node_build_a(rt,a->block,rightoid,xid,subtype,st,0,0,fixed,keysize,valsize,0,1,rows+split,count-split))goto split_done;
  memcpy(left,lt,a->block);memcpy(right,rt,a->block);result=0;
 }
split_done:a->io->free(a->io->context,rows);a->io->free(a->io->context,lt);a->io->free(a->io->context,rt);return result;
}
/* Grow a root leaf by one level after an edit split. This handles the base
 * case only; propagation through a full internal ancestor remains separate. */
static int btree_root_leaf_split_a(Apfs*a,const u8*old,u8*left,u8*right,u8*newroot,
 u64 leftoid,u64 rightoid,u64 rootoid,u64 leftref,u64 rightref,u64 rootref,u64 xid,
 int fixed,unsigned keysize,unsigned valsize,int remove,const u8*key,unsigned kn,
 const u8*value,unsigned vn,AKeyCompare compare,void*compare_arg){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!old||!left||!right||!newroot||left==right||left==newroot||right==newroot||old==left||old==right||old==newroot||
    !leftoid||!rightoid||!rootoid||leftoid==rightoid||rootoid==leftoid||rootoid==rightoid||!leftref||!rightref||!rootref||leftref==rightref||rootref==leftref||rootref==rightref||!compare)return -1;
 ANode before;if(node_fields_a(a,(u8*)old,&before,keysize,valsize,1,0,7)||before.level||a->block<4096)return -1;
 u8*lt=a->io->alloc(a->io->context,a->block),*rt=a->io->alloc(a->io->context,a->block),*rtop=a->io->alloc(a->io->context,a->block);if(!lt||!rt||!rtop){if(lt)a->io->free(a->io->context,lt);if(rt)a->io->free(a->io->context,rt);if(rtop)a->io->free(a->io->context,rtop);return -1;}
 int result=-1,found=0;for(unsigned j=0;j<before.n;j++){ARecord r;if(record_a(&before,j,&r))goto root_split_done;if(compare(r.k,r.kn,key,kn,compare_arg)==0)found=1;}
 if(btree_leaf_split_edit_a(a,old,lt,rt,leftoid,rightoid,xid,1,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg))goto root_split_done;
 {ANode ln,rn;ARecord lk,rk;if(node_fields_a(a,lt,&ln,keysize,valsize,0,0,7)||node_fields_a(a,rt,&rn,keysize,valsize,0,0,7)||record_a(&ln,0,&lk)||record_a(&rn,0,&rk)||compare(lk.k,lk.kn,rk.k,rk.kn,compare_arg)>=0)goto root_split_done;
  u8 lref[8],rref[8];aw64(lref,leftref);aw64(rref,rightref);AWriteRecord rows[2]={{lk.k,lref,lk.kn,8},{rk.k,rref,rk.kn,8}};
  u64 oldkeys=al8(old+a->block-16),oldnodes=al8(old+a->block-8);if(!oldnodes||oldnodes>~(u64)0-2||oldkeys!=before.n)goto root_split_done;
  if(remove&&!found)goto root_split_done;u64 keys=oldkeys;if(remove){if(!keys)goto root_split_done;keys--;}else if(!found){if(keys==~(u64)0)goto root_split_done;keys++;}
  u32 info=al4(old+a->block-40);if(btree_node_build_a(rtop,a->block,rootoid,xid,al4(old+28),al4(old+24)&0xc0000000u,1,1,fixed,keysize,valsize,info,oldnodes+2,rows,2))goto root_split_done;
  aw64(rtop+a->block-16,keys);checksum_set_a(rtop,a->block);if(checksum_a(rtop,a->block))goto root_split_done;
 }
 memcpy(left,lt,a->block);memcpy(right,rt,a->block);memcpy(newroot,rtop,a->block);result=0;
root_split_done:a->io->free(a->io->context,lt);a->io->free(a->io->context,rt);a->io->free(a->io->context,rtop);return result;
}
/* Replace one internal child fence/reference and optionally insert its new
 * right sibling. Returns split=1 when two non-root nodes are emitted; caller
 * must propagate that split and grow the root if this was the root node. */
static int btree_internal_child_edit_a(Apfs*a,const u8*old,u8*leftout,u8*rightout,u64 leftoid,u64 rightoid,u64 xid,
 int root,int fixed,unsigned keysize,unsigned valsize,unsigned slot,u64 oldref,
 const u8*leftkey,unsigned leftkn,u64 leftref,const u8*rightkey,unsigned rightkn,u64 rightref,int add_right,
 AKeyCompare compare,void*compare_arg,int*split_out){
 if(split_out)*split_out=0;
 if(!a||!a->io||!a->io->alloc||!a->io->free||!old||!leftout||leftout==old||(rightout&&(rightout==old||rightout==leftout))||(add_right&&!rightout)||
    !leftoid||!xid||!leftkey||!leftkn||!leftref||!compare||!split_out||(add_right&&(!rightoid||rightoid==leftoid||!rightkey||!rightkn||!rightref||rightref==leftref)))return -1;
 if(checksum_a(old,a->block)||((al4(old+24)&65535)!=2&&(al4(old+24)&65535)!=3)||!al8(old+16)||xid<=al8(old+16))return -1;
 ANode n;if(node_fields_a(a,(u8*)old,&n,keysize,valsize,root,-1,7)||!n.level||!!(n.flags&4)!=!!fixed||slot>=n.n)return -1;
 unsigned cap=n.n+(add_right?1:0);if(!cap||cap>65535)return -1;
 AWriteRecord*rows=a->io->alloc(a->io->context,(size_t)cap*sizeof *rows);u8*lt=a->io->alloc(a->io->context,a->block);u8*rt=add_right?a->io->alloc(a->io->context,a->block):NULL;
 if(!rows||!lt||(add_right&&!rt)){if(rows)a->io->free(a->io->context,rows);if(lt)a->io->free(a->io->context,lt);if(rt)a->io->free(a->io->context,rt);return -1;}
 int result=-1;u8 lref[8],rref[8];aw64(lref,leftref);aw64(rref,rightref);
 for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r)||r.vn!=8)goto internal_done;rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};if(j&&compare(rows[j-1].k,rows[j-1].kn,r.k,r.kn,compare_arg)>=0)goto internal_done;}
 if(al8(rows[slot].v)!=oldref)goto internal_done;rows[slot]=(AWriteRecord){leftkey,lref,leftkn,8};
 if(add_right){for(unsigned j=n.n;j>slot+1;j--)rows[j]=rows[j-1];rows[slot+1]=(AWriteRecord){rightkey,rref,rightkn,8};}
 for(unsigned j=1;j<cap;j++)if(compare(rows[j-1].k,rows[j-1].kn,rows[j].k,rows[j].kn,compare_arg)>=0)goto internal_done;
 {u64 bytes=0;unsigned stride=fixed?4:8;for(unsigned j=0;j<cap;j++){if((fixed&&rows[j].kn!=keysize)||rows[j].kn>65535||rows[j].vn!=8||bytes>~(u64)0-rows[j].kn-rows[j].vn)goto internal_done;bytes+=rows[j].kn+rows[j].vn;}
  u64 need=56+(u64)cap*stride+bytes,limit=a->block-(root?40:0);u32 subtype=al4(old+28);
  u32 stored=al4(old+24)&0xc0000000u;
  if(need<=limit){u32 info=root?al4(old+a->block-40):0;u64 nodes=root?al8(old+a->block-8)+(add_right?1:0):1;
   if(root&&(!al8(old+a->block-8)||nodes<al8(old+a->block-8)))goto internal_done;
   if(btree_node_build_a(lt,a->block,leftoid,xid,subtype,stored,root,n.level,fixed,keysize,valsize,info,nodes,rows,cap))goto internal_done;
   memcpy(leftout,lt,a->block);*split_out=0;result=0;
  }else{
   if(!rightout||cap<2||leftoid==rightoid)goto internal_done;
   u64 total=0,prefix=0,best=~(u64)0;unsigned cut=0;
   for(unsigned j=0;j<cap;j++)total+=rows[j].kn+rows[j].vn;
   for(unsigned j=1;j<cap;j++){prefix+=rows[j-1].kn+rows[j-1].vn;u64 lneed=56+(u64)j*stride+prefix,rneed=56+(u64)(cap-j)*stride+(total-prefix);
    if(lneed>a->block||rneed>a->block)continue;u64 d=prefix>(total-prefix)?prefix-(total-prefix):(total-prefix)-prefix;if(d<best){best=d;cut=j;}}
   if(!cut||btree_node_build_a(lt,a->block,leftoid,xid,subtype,stored,0,n.level,fixed,keysize,valsize,0,1,rows,cut)||
      btree_node_build_a(rt,a->block,rightoid,xid,subtype,stored,0,n.level,fixed,keysize,valsize,0,1,rows+cut,cap-cut))goto internal_done;
   memcpy(leftout,lt,a->block);memcpy(rightout,rt,a->block);*split_out=1;result=0;
  }
 }
internal_done:a->io->free(a->io->context,rows);a->io->free(a->io->context,lt);if(rt)a->io->free(a->io->context,rt);return result;
}
static int btree_root_counts_a(Apfs*a,u8*b,u64 keys,u64 nodes){
 if(!a||!b||!nodes||checksum_a(b,a->block)||!(al2(b+32)&1))return -1;aw64(b+a->block-16,keys);aw64(b+a->block-8,nodes);checksum_set_a(b,a->block);return checksum_a(b,a->block);
}
static int btree_path_output_valid_a(const u8*const*oldb,const u64*oldrefs,unsigned depth,u8**out,u64*oids,u64*refs,const u8*used,unsigned capacity,unsigned index){
 if(index>=capacity||!out[index]||!oids[index]||!refs[index])return -1;
 for(unsigned j=0;j<depth;j++)if(out[index]==oldb[j]||oids[index]==al8(oldb[j]+8)||refs[index]==oldrefs[j])return -1;
 for(unsigned j=0;j<capacity;j++)if(j!=index&&(out[index]==out[j]||oids[index]==oids[j]||refs[index]==refs[j]))return -1;
 for(unsigned j=0;j<capacity;j++)if(used[j]&&j!=index&&(out[index]==out[j]||oids[index]==oids[j]||refs[index]==refs[j]))return -1;
 return 0;
}
/* Resolve a prevalidated path edit into caller-reserved COW buffers. Slots
 * [2*level,2*level+1] hold possible siblings; the final slot is a grown root.
 * No ForeignIo writes occur here. The caller still owns OMAP/allocator/commit. */
static int btree_path_edit_split_a(Apfs*a,const u8*const*oldb,const u64*oldrefs,const unsigned*slots,unsigned depth,
 int fixed,unsigned keysize,unsigned valsize,u64 xid,int remove,const u8*key,unsigned kn,const u8*value,unsigned vn,
 AKeyCompare compare,void*compare_arg,u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*rootref,int*root_grew){
 if(rootref)*rootref=0;if(root_grew)*root_grew=0;
 if(!a||!a->io||!oldb||!oldrefs||!slots||!depth||depth>APFS_DEPTH||!key||!kn||!compare||!out||!oids||!refs||!used||capacity<2*depth+1||!rootref||!root_grew)return -1;
 memset(used,0,capacity);ANode root;if(!oldb[0]||node_fields_a(a,(u8*)oldb[0],&root,keysize,valsize,1,-1,7)||root.level+1!=depth)return -1;
 for(unsigned i=0;i<depth;i++)if(!oldb[i]||checksum_a(oldb[i],a->block)||!al8(oldb[i]+16)||xid<=al8(oldb[i]+16))return -1;
 unsigned root_slot=2*depth,leaf=depth-1,leaf_slot=2*leaf;int found=0,split=0,result=-1;u64 node_delta=0,oldkeys=al8(oldb[0]+a->block-16),oldnodes=al8(oldb[0]+a->block-8),keys=oldkeys;
 ANode ln;ARecord first,second;const u8*min0,*min1=NULL;unsigned min0n,min1n=0;u64 ref0,ref1=0;int have_right=0;
 {ANode lnold;if(node_fields_a(a,(u8*)oldb[leaf],&lnold,keysize,valsize,leaf==0,0,7)||lnold.level)return -1;
  for(unsigned j=0;j<lnold.n;j++){ARecord r;if(record_a(&lnold,j,&r))return -1;int c=compare(r.k,r.kn,key,kn,compare_arg);if(!c)found=1;if(j){ARecord prev;if(record_a(&lnold,j-1,&prev)||compare(prev.k,prev.kn,r.k,r.kn,compare_arg)>=0)return -1;}}
 }
 if(remove&&!found)return -1;if(remove){if(!keys)return -1;keys--;}else if(!found){if(keys==~(u64)0)return -1;keys++;}
 if(depth==1){
  if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,0))goto finish;
  if(!btree_leaf_edit_a(a,oldb[0],out[0],oids[0],xid,1,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg)){used[0]=1;*rootref=refs[0];result=0;goto finish;}
  if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,1)||btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,root_slot))goto finish;
  if(btree_root_leaf_split_a(a,oldb[0],out[0],out[1],out[root_slot],oids[0],oids[1],oids[root_slot],refs[0],refs[1],refs[root_slot],xid,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg))goto finish;
  used[0]=used[1]=used[root_slot]=1;*rootref=refs[root_slot];*root_grew=1;result=0;goto finish;
 }
 if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,leaf_slot))goto finish;
 if(!btree_leaf_edit_a(a,oldb[leaf],out[leaf_slot],oids[leaf_slot],xid,0,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg)){
  used[leaf_slot]=1;if(node_fields_a(a,out[leaf_slot],&ln,keysize,valsize,0,0,7)||record_a(&ln,0,&first))goto finish;
  min0=first.k;min0n=first.kn;ref0=refs[leaf_slot];
 }else{
  unsigned ri=leaf_slot+1;if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,ri))goto finish;
  if(btree_leaf_split_edit_a(a,oldb[leaf],out[leaf_slot],out[ri],oids[leaf_slot],oids[ri],xid,0,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg))goto finish;
  if(node_fields_a(a,out[leaf_slot],&ln,keysize,valsize,0,0,7)||record_a(&ln,0,&first))goto finish;ANode rn;
  if(node_fields_a(a,out[ri],&rn,keysize,valsize,0,0,7)||record_a(&rn,0,&second))goto finish;
  min0=first.k;min0n=first.kn;min1=second.k;min1n=second.kn;ref0=refs[leaf_slot];ref1=refs[ri];have_right=1;used[leaf_slot]=used[ri]=1;node_delta++;
 }
 for(unsigned p=leaf;p>0;p--){unsigned parent=p-1,oi=2*parent,oright=oi+1;if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,oi)||btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,oright))goto finish;
  if(btree_internal_child_edit_a(a,oldb[parent],out[oi],out[oright],oids[oi],oids[oright],xid,parent==0,fixed,keysize,valsize,slots[parent],oldrefs[p],min0,min0n,ref0,min1,min1n,ref1,have_right,compare,compare_arg,&split))goto finish;
  used[oi]=1;if(split){used[oright]=1;node_delta++;}
  if(parent==0){
   if(split){if(btree_path_output_valid_a(oldb,oldrefs,depth,out,oids,refs,used,capacity,root_slot)||root.level+1>=APFS_DEPTH||node_delta>=~(u64)0-oldnodes)goto finish;
    ANode lnode,rnode;ARecord lk,rk;if(node_fields_a(a,out[oi],&lnode,keysize,valsize,0,root.level,7)||node_fields_a(a,out[oright],&rnode,keysize,valsize,0,root.level,7)||record_a(&lnode,0,&lk)||record_a(&rnode,0,&rk))goto finish;
    u8 lrefbytes[8],rrefbytes[8];aw64(lrefbytes,refs[oi]);aw64(rrefbytes,refs[oright]);AWriteRecord rr[2]={{lk.k,lrefbytes,lk.kn,8},{rk.k,rrefbytes,rk.kn,8}};
    u64 nn=oldnodes+node_delta+1;if(btree_node_build_a(out[root_slot],a->block,oids[root_slot],xid,al4(oldb[0]+28),al4(oldb[0]+24)&0xc0000000u,1,root.level+1,fixed,keysize,valsize,al4(oldb[0]+a->block-40),nn,rr,2)||btree_root_counts_a(a,out[root_slot],keys,nn))goto finish;
    used[root_slot]=1;*rootref=refs[root_slot];*root_grew=1;
   }else{
    if(node_delta>~(u64)0-oldnodes||btree_root_counts_a(a,out[oi],keys,oldnodes+node_delta))goto finish;
    *rootref=refs[oi];
   }
   result=0;goto finish;
  }
  ANode nn;ARecord a0,a1;if(node_fields_a(a,out[oi],&nn,keysize,valsize,0,root.level-parent,7)||record_a(&nn,0,&a0))goto finish;
  min0=a0.k;min0n=a0.kn;ref0=refs[oi];have_right=split;
  if(split){if(node_fields_a(a,out[oright],&nn,keysize,valsize,0,root.level-parent,7)||record_a(&nn,0,&a1))goto finish;min1=a1.k;min1n=a1.kn;ref1=refs[oright];}
 }
finish:if(result){memset(used,0,capacity);*rootref=0;*root_grew=0;}return result;
}
/* Copy and edit one already-resolved root-to-leaf path, bottom-up. Each node
 * gets its caller-reserved object id/reference; the caller still must publish
 * all mappings through the OMAP and checkpoint transaction. Splits are refused. */
static int btree_path_edit_a(Apfs*a,const u8*const*oldb,u8*const*newb,const u64*oldref,
 const u64*newoid,const u64*newref,const unsigned*slot,unsigned depth,int fixed,
 unsigned keysize,unsigned valsize,u64 xid,int remove,const u8*key,unsigned kn,
 const u8*value,unsigned vn,AKeyCompare compare,void*compare_arg){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!oldb||!newb||!oldref||!newoid||!newref||!slot||!depth||depth>APFS_DEPTH||!compare)return -1;
 ANode root;if(!oldb[0]||!newb[0]||node_fields_a(a,(u8*)oldb[0],&root,keysize,valsize,1,-1,7)||root.level+1!=depth)return -1;
 for(unsigned i=0;i<depth;i++)for(unsigned j=0;j<depth;j++)if(i!=j&&(oldb[i]==oldb[j]||newb[i]==newb[j]||newb[i]==oldb[j]))return -1;
 for(unsigned i=0;i<depth;i++)if(!oldb[i]||!newb[i]||oldb[i]==newb[i]||!newoid[i]||!newref[i]||checksum_a(oldb[i],a->block)||
    ((al4(oldb[i]+24)&65535)!=2&&(al4(oldb[i]+24)&65535)!=3)||!al8(oldb[i]+16)||xid<=al8(oldb[i]+16)||!!(al2(oldb[i]+32)&4)!=!!fixed||(i&&(!oldref[i]||oldref[i]==newref[i])))return -1;
 unsigned leaf=depth-1;int rc=btree_leaf_edit_a(a,oldb[leaf],newb[leaf],newoid[leaf],xid,leaf==0,fixed,keysize,valsize,remove,key,kn,value,vn,compare,compare_arg);
 if(rc)return rc;ANode child;if(node_fields_a(a,newb[leaf],&child,keysize,valsize,leaf==0,0,7))return -1;ARecord first;
 if(record_a(&child,0,&first))return -1;const u8*minimum=first.k;unsigned minlen=first.kn;
 for(unsigned p=leaf;p>0;p--){unsigned parent=p-1;ANode n;
  if(node_fields_a(a,(u8*)oldb[parent],&n,keysize,valsize,parent==0,root.level-parent,7)||n.level==0||slot[parent]>=n.n)return -1;
  AWriteRecord*rows=a->io->alloc(a->io->context,(size_t)n.n*sizeof *rows);if(!rows)return -1;int result=-1;
  for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r))goto parent_done;rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};
   if(j&&compare(rows[j-1].k,rows[j-1].kn,r.k,r.kn,compare_arg)>=0)goto parent_done;
  }
  if(rows[slot[parent]].vn!=8||al8(rows[slot[parent]].v)!=oldref[p])goto parent_done;
  rows[slot[parent]].k=minimum;rows[slot[parent]].kn=minlen;u8 refbytes[8];aw64(refbytes,newref[p]);rows[slot[parent]].v=refbytes;
  for(unsigned j=1;j<n.n;j++)if(compare(rows[j-1].k,rows[j-1].kn,rows[j].k,rows[j].kn,compare_arg)>=0)goto parent_done;
  {u32 info=parent==0?al4(oldb[parent]+a->block-40):0;u64 nodes=parent==0?al8(oldb[parent]+a->block-8):1;
   result=btree_node_build_a(newb[parent],a->block,newoid[parent],xid,al4(oldb[parent]+28),al4(oldb[parent]+24)&0xc0000000u,parent==0,n.level,fixed,keysize,valsize,info,nodes,rows,n.n);}
parent_done:a->io->free(a->io->context,rows);if(result)return result;
  if(node_fields_a(a,newb[parent],&n,keysize,valsize,parent==0,root.level-parent,7)||record_a(&n,0,&first))return -1;minimum=first.k;minlen=first.kn;
 }
 return 0;
}
typedef int(*AReadTreeRef)(void*,u64,u8*);
static void btree_path_release_a(Apfs*a,u8**nodes,unsigned depth){if(!a||!nodes)return;for(unsigned j=0;j<depth;j++)if(nodes[j]){a->io->free(a->io->context,nodes[j]);nodes[j]=NULL;}}
/* Resolve the floor-fence path for a key. read_ref maps virtual OIDs or
 * physical tree references to checked blocks; no disk writes occur here. */
static int btree_path_find_a(Apfs*a,u64 root_ref,int physical,int fixed,unsigned keysize,unsigned valsize,
 const u8*key,unsigned kn,AKeyCompare compare,void*compare_arg,AReadTreeRef read_ref,void*read_arg,
 u8**nodes,u64*refs,unsigned*slots,unsigned capacity,unsigned*depth_out){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!root_ref||!key||!kn||!compare||!read_ref||!nodes||!refs||!slots||!capacity||capacity>APFS_DEPTH||!depth_out)return -1;
 *depth_out=0;for(unsigned j=0;j<capacity;j++)nodes[j]=NULL;u64 ref=root_ref,seen[APFS_DEPTH];int expected=-1,result=-1;
 for(unsigned d=0;d<capacity;d++){
  for(unsigned j=0;j<d;j++)if(seen[j]==ref)goto done;seen[d]=ref;
  u8*b=a->io->alloc(a->io->context,a->block);if(!b)goto done;nodes[d]=b;
  if(read_ref(read_arg,ref,b)||checksum_a(b,a->block)||((al4(b+24)&65535)!=(d?3:2))||!al8(b+16)||al8(b+16)>a->xid||
     (!physical&&al8(b+8)!=ref))goto done;
  ANode n;if(node_fields_a(a,b,&n,keysize,valsize,d==0,expected,7)||!!(n.flags&4)!=!!fixed)goto done;
  for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r))goto done;
   if(j){ARecord prev;if(record_a(&n,j-1,&prev)||compare(prev.k,prev.kn,r.k,r.kn,compare_arg)>=0)goto done;}
  }
  refs[d]=ref;*depth_out=d+1;
  if(!n.level){slots[d]=0;result=0;goto done;}
  int selected=0;
  for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r))goto done;if(compare(r.k,r.kn,key,kn,compare_arg)<=0)selected=j;else break;}
  ARecord child;if(record_a(&n,selected,&child)||child.vn!=8||!al8(child.v))goto done;
  slots[d]=selected;ref=al8(child.v);expected=n.level-1;
 }
 done:if(result)btree_path_release_a(a,nodes,capacity);return result;
}
static int omap_object_build_a(Apfs*a,const u8*old,u8*out,u64 new_paddr,u64 xid,u64 new_root){
 if(!a||!old||!out||old==out||!new_paddr||!new_root||!xid||!physical_range_a(a,new_paddr,1)||!physical_range_a(a,new_root,1)||
    checksum_a(old,a->block)||(al4(old+24)&0xffffu)!=11||(al4(old+24)&0x40000000u)==0||
    (al4(old+32)&~1u)||(al4(old+40)&0xc0000000u)!=0x40000000u||!al8(old+48)||xid<=al8(old+16))return -1;
 memcpy(out,old,a->block);aw64(out+8,new_paddr);aw64(out+16,xid);aw64(out+48,new_root);checksum_set_a(out,a->block);return checksum_a(out,a->block);
}
static int omap_key_compare_a(const u8*x,unsigned xn,const u8*y,unsigned yn,void*arg){
 (void)arg;if(xn!=16||yn!=16)return xn<yn?-1:xn>yn?1:0;u64 xo=al8(x),yo=al8(y);if(xo!=yo)return xo<yo?-1:1;u64 xx=al8(x+8),yx=al8(y+8);return xx<yx?-1:xx>yx?1:0;
}
static int omap_read_ref_a(void*x,u64 ref,u8*out){
 Apfs*a=x;if(!a||!out||!physical_range_a(a,ref,1)||ref>~(u64)0/a->block)return -1;return abytes(a,ref*a->block,out,a->block);
}
/* Resolve and plan one OMAP mapping edit through any reader. A view at the new
 * XID permits later edits in the same transaction to consume earlier staged nodes. */
static int omap_retire_plan_a(Apfs*a,u64 root_ref,u64 oid,u64 version_xid,u64 retired_xid,
 AReadTreeRef read_ref,void*read_arg,u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*newroot,int*root_grew){
 if(!a||!a->io||!root_ref||!oid||!version_xid||!retired_xid||retired_xid>=version_xid)return -1;
 Apfs view=*a;view.xid=version_xid;u8 key[16];aw64(key,oid);aw64(key+8,retired_xid);
 u8*nodes[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;int rc=-1;
 if(btree_path_find_a(&view,root_ref,1,1,16,16,key,sizeof key,omap_key_compare_a,NULL,read_ref,read_arg,nodes,oldrefs,slots,APFS_DEPTH,&depth))return -1;
 {u8 value[16];aw32(value,APFS_OMAP_VAL_DELETED);aw32(value+4,view.block);aw64(value+8,0);
  rc=btree_path_edit_split_a(&view,(const u8*const*)nodes,oldrefs,slots,depth,1,16,16,version_xid,0,key,sizeof key,value,sizeof value,
      omap_key_compare_a,NULL,out,oids,refs,used,capacity,newroot,root_grew);}
 btree_path_release_a(&view,nodes,depth);return rc;
}
static int omap_mapping_edit_plan_reader_a(Apfs*a,u64 root_ref,u64 oid,u64 version_xid,u64 target_block,
 AReadTreeRef read_ref,void*read_arg,u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*newroot,int*root_grew){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!root_ref||!oid||oid>APFS_ID_MASK||!version_xid||version_xid<=a->xid||
    !physical_range_a(a,target_block,1)||!read_ref||!out||!oids||!refs||!used||!newroot||!root_grew)return -1;
 Apfs view=*a;view.xid=version_xid;u8 key[16];aw64(key,oid);aw64(key+8,version_xid);
 u8*nodes[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;int result=-1;
 if(btree_path_find_a(&view,root_ref,1,1,16,16,key,sizeof key,omap_key_compare_a,NULL,read_ref,read_arg,nodes,oldrefs,slots,APFS_DEPTH,&depth))return -1;
 for(unsigned j=0;j<depth;j++)if(al4(nodes[j]+28)!=11||al8(nodes[j]+8)!=oldrefs[j]||
    (al4(nodes[j]+24)&0xc0000000u)!=APFS_OBJECT_PHYSICAL)goto done;
 {const u8*f=nodes[0]+view.block-40;if(al4(f+4)!=view.block||al4(f+8)!=16||al4(f+12)!=16||!(al4(f)&16))goto done;}
 {u8 value[16];aw32(value,0);aw32(value+4,view.block);aw64(value+8,target_block);
  result=btree_path_edit_split_a(&view,(const u8*const*)nodes,oldrefs,slots,depth,1,16,16,version_xid,0,key,sizeof key,value,sizeof value,
   omap_key_compare_a,NULL,out,oids,refs,used,capacity,newroot,root_grew);
 }
 if(result)goto done;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  int isroot=*root_grew?j==2*depth:j==0;ANode n;
  if(al4(out[j]+28)!=11||checksum_a(out[j],view.block)||node_fields_a(&view,out[j],&n,16,16,isroot,-1,7)||!(n.flags&4))goto done;
  if(isroot){const u8*f=out[j]+view.block-40;if(al4(f+4)!=view.block||al4(f+8)!=16||al4(f+12)!=16||!(al4(f)&16))goto done;}
 }
 result=0;
done:btree_path_release_a(&view,nodes,depth);if(result){memset(used,0,capacity);*newroot=0;*root_grew=0;}return result;
}
/* Single-edit wrapper retained for the standalone planner and tests. */
static int omap_mapping_edit_plan_a(Apfs*a,u64 root_ref,u64 oid,u64 version_xid,u64 target_block,
 u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*newroot,int*root_grew){
 return omap_mapping_edit_plan_reader_a(a,root_ref,oid,version_xid,target_block,omap_read_ref_a,a,
    out,oids,refs,used,capacity,newroot,root_grew);
}

enum { APFS_TX_FILE_DATA,APFS_TX_METADATA,APFS_TX_CHECKPOINT_DATA,APFS_TX_CHECKPOINT_MAP,APFS_TX_PUBLISH };
enum { APFS_TX_FAILED=-1,APFS_TX_UNCERTAIN=-2 };
typedef struct {u64 block;u8*data;unsigned phase;} ApfsTxEntry;
typedef struct {Apfs*a;ApfsTxEntry*entry;u64*reserved;unsigned count,capacity,reserved_count,reserved_capacity;int attempted,committed;} ApfsTx;
typedef struct {u64 block,bitmap_paddr;unsigned bitmap_index,bitmap_count;} ApfsIpAllocation;
static int spaceman_ip_alloc_cow_a(Apfs*,const u8*,size_t,const u8*,size_t,unsigned,u64,const u64*,unsigned,u8*,u8*,ApfsIpAllocation*);
/* A transaction buffer never writes while being assembled. Callers must first
 * complete write-profile preflight and reserve fresh, unreachable COW blocks.
 * The final publish phase is singular; failure at it is reported as uncertain. */
static int tx_begin_a(ApfsTx*t,Apfs*a,unsigned capacity){
 if(!t||!a||!a->io||!a->io->write||!a->io->flush||a->fusion||a->sealed||a->block<4096||a->block%512||!capacity||capacity>4096)return -1;
 memset(t,0,sizeof *t);size_t bytes=(size_t)capacity*sizeof(ApfsTxEntry);
 t->entry=a->io->alloc(a->io->context,bytes);t->reserved=a->io->alloc(a->io->context,(size_t)capacity*sizeof(u64));
 if(!t->entry||!t->reserved){if(t->entry)a->io->free(a->io->context,t->entry);if(t->reserved)a->io->free(a->io->context,t->reserved);memset(t,0,sizeof *t);return -1;}
 memset(t->entry,0,bytes);t->a=a;t->capacity=capacity;t->reserved_capacity=capacity;return 0;
}
static void tx_dispose_a(ApfsTx*t){
 if(!t||!t->a||!t->entry)return;for(unsigned j=0;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->a->io->free(t->a->io->context,t->entry);if(t->reserved)t->a->io->free(t->a->io->context,t->reserved);memset(t,0,sizeof *t);
}
static int tx_stage_a(ApfsTx*t,unsigned phase,u64 block,const void*data){
 if(!t||!t->a||!t->entry||t->attempted||phase>APFS_TX_PUBLISH||!data||!physical_range_a(t->a,block,1))return -1;
 if(!block&&phase!=APFS_TX_PUBLISH)return -1;
 if(phase==APFS_TX_PUBLISH&&((al4((const u8*)data+24)&65535)!=1||memcmp((const u8*)data+32,"NXSB",4)||
    checksum_a(data,t->a->block)||!t->a->container_xid||al8((const u8*)data+16)<=t->a->container_xid))return -1;
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==block){
  if(t->entry[j].phase!=phase)return -1;memcpy(t->entry[j].data,data,t->a->block);return 0;
 }
 if(t->count==t->capacity)return -1;u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);if(!copy)return -1;
 memcpy(copy,data,t->a->block);t->entry[t->count++]=(ApfsTxEntry){block,copy,phase};return 0;
}
static int tx_reserve_exact_a(ApfsTx*t,u64 block){
 if(!t||!t->a||!t->reserved||t->attempted||!physical_range_a(t->a,block,1))return -1;
 for(unsigned j=0;j<t->reserved_count;j++)if(t->reserved[j]==block)return 0;
 if(t->reserved_count==t->reserved_capacity)return -1;
 t->reserved[t->reserved_count++]=block;return 0;
}
static void tx_unreserve_block_a(ApfsTx*t,u64 block){
 if(!t||!t->reserved)return;for(unsigned j=0;j<t->reserved_count;j++)if(t->reserved[j]==block){
  for(unsigned k=j;k+1<t->reserved_count;k++)t->reserved[k]=t->reserved[k+1];t->reserved_count--;return;}
}
static int tx_stage_omap_object_a(ApfsTx*t,const u8*old,u64 new_paddr,u64 xid,u64 new_root){
 if(!t||!t->a)return -1;u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);if(!copy)return -1;
 int rc=-1;if(omap_object_build_a(t->a,old,copy,new_paddr,xid,new_root))goto done;
 rc=tx_stage_a(t,APFS_TX_METADATA,new_paddr,copy);
done:t->a->io->free(t->a->io->context,copy);return rc;
}
static int tx_stage_spaceman_ip_alloc_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_bitmaps,size_t old_bitmaps_bytes,unsigned bitmap_index,u64 xid,
 const u64*reserved,unsigned reserved_count,u64 new_sm_paddr,ApfsIpAllocation*out){
 if(t&&!reserved_count){reserved=t->reserved;reserved_count=t->reserved_count;}
 if(!t||!t->a||!t->a->block||!t->entry||t->attempted||t->count>t->capacity||sm_bytes!=t->a->block||!old_sm||!old_bitmaps||!reserved||!reserved_count||!new_sm_paddr||!out||
    !physical_range_a(t->a,new_sm_paddr,1)||t->count>SIZE_MAX/t->a->block)return -1;
 /* The replacement Spaceman is an ephemeral object of the checkpoint data ring,
  * not of the internal pool: mkapfs lays it at CPOINT_DATA_BASE+1 and the pool
  * carries only its CIB/CAB and chunk bitmaps. What must hold is that the caller
  * reserved the block it hands over. */
 int has_new_sm=0;
 for(unsigned i=0;i<reserved_count;i++)if(reserved[i]==new_sm_paddr)has_new_sm=1;
 if(!has_new_sm)return -1;
 u32 bm_size=al4(old_sm+160);if(!bm_size||bm_size>SIZE_MAX/t->a->block||old_bitmaps_bytes!=(size_t)bm_size*t->a->block)return -1;
 u8*sm=t->a->io->alloc(t->a->io->context,sm_bytes),*bms=t->a->io->alloc(t->a->io->context,old_bitmaps_bytes);
 if(!sm||!bms){if(sm)t->a->io->free(t->a->io->context,sm);if(bms)t->a->io->free(t->a->io->context,bms);return -1;}
 size_t saved_bytes=(size_t)t->count*t->a->block;u8*saved=saved_bytes?t->a->io->alloc(t->a->io->context,saved_bytes):NULL;
 if(saved_bytes&&!saved){t->a->io->free(t->a->io->context,sm);t->a->io->free(t->a->io->context,bms);return -1;}
 unsigned initial=t->count,reserved_initial=t->reserved_count;for(unsigned j=0;j<initial;j++)memcpy(saved+(size_t)j*t->a->block,t->entry[j].data,t->a->block);
 ApfsIpAllocation alloc;int rc=-1;
 if(spaceman_ip_alloc_cow_a(t->a,old_sm,sm_bytes,old_bitmaps,old_bitmaps_bytes,bitmap_index,xid,reserved,reserved_count,sm,bms,&alloc))goto done;
 if((alloc.block&&alloc.block==new_sm_paddr)||tx_reserve_exact_a(t,new_sm_paddr)||(alloc.block&&tx_reserve_exact_a(t,alloc.block)))goto done;
 u32 bitmap_off=al4(old_sm+328);   /* sm_ip_bitmap_offset */
 for(u32 i=0;i<bm_size;i++)if(al2(old_sm+bitmap_off+(u64)i*2)!=al2(sm+bitmap_off+(u64)i*2)){
  u64 paddr=al8(old_sm+168)+al2(sm+bitmap_off+(u64)i*2);
  if(paddr==new_sm_paddr||paddr==alloc.block||tx_reserve_exact_a(t,paddr)||tx_stage_a(t,APFS_TX_METADATA,paddr,bms+(size_t)i*t->a->block))goto done;
 }
 if(tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,new_sm_paddr,sm))goto done;
 *out=alloc;rc=0;
done:if(rc){for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
  t->count=initial;t->reserved_count=reserved_initial;for(unsigned j=0;j<initial;j++)memcpy(t->entry[j].data,saved+(size_t)j*t->a->block,t->a->block);}
 t->a->io->free(t->a->io->context,sm);t->a->io->free(t->a->io->context,bms);if(saved)t->a->io->free(t->a->io->context,saved);return rc;
}
static int tx_stage_omap_mapping_a(ApfsTx*t,const u8*oldomap,u64 new_omap_paddr,u64 old_root_ref,
 u64 oid,u64 version_xid,u64 target_block,u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,
 u64*newroot,int*root_grew){
 if(!t||!t->a||!oldomap||!new_omap_paddr||!old_root_ref||al8(oldomap+48)!=old_root_ref||
    !physical_range_a(t->a,new_omap_paddr,1)||new_omap_paddr==al8(oldomap+8))return -1;
 if(omap_mapping_edit_plan_a(t->a,old_root_ref,oid,version_xid,target_block,out,oids,refs,used,capacity,newroot,root_grew))return -1;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  if(oids[j]!=refs[j]||refs[j]==new_omap_paddr||!physical_range_a(t->a,refs[j],1)||
     checksum_a(out[j],t->a->block)||al8(out[j]+8)!=oids[j]||al8(out[j]+16)!=version_xid||
     (al4(out[j]+24)&0xffffu)!=(al2(out[j]+32)&1?2:3)||al4(out[j]+28)!=11)return -1;
  aw32(out[j]+24,al4(out[j]+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(out[j],t->a->block);
  if(checksum_a(out[j],t->a->block)||tx_stage_a(t,APFS_TX_METADATA,refs[j],out[j]))return -1;
 }
 return tx_stage_omap_object_a(t,oldomap,new_omap_paddr,version_xid,*newroot);
}
typedef struct {u64 oid,target_block;
 /* When non-zero, the mapping that this one supersedes was written at this
  * version, and it is retired in the same batch by a record of the same oid at
  * that version carrying APFS_OMAP_VAL_DELETED. Without it the old record stays
  * in the object map unreachable from the current checkpoint, which apfsck
  * reports as a leaked omap record. */
 u64 retired_xid;} ApfsOmapInsert;
typedef struct {Apfs*a;ApfsTx*t;u8**nodes;const u64*refs;const u8*used;size_t slots;u64 version_xid;int lower_same_xid;} OmapTxReader;
static int omap_tx_read_ref_a(void*x,u64 ref,u8*out){
 OmapTxReader*r=x;if(!r||!r->a||!r->t||!out)return -1;
 for(size_t j=0;j<r->slots;j++)if(r->used[j]&&r->refs[j]==ref){
  memcpy(out,r->nodes[j],r->a->block);
  if(r->lower_same_xid&&al8(out+16)==r->version_xid){if(r->version_xid<=1)return -1;aw64(out+16,r->version_xid-1);checksum_set_a(out,r->a->block);}
  return checksum_a(out,r->a->block);
 }
 for(unsigned j=r->t->count;j>0;j--){ApfsTxEntry*e=&r->t->entry[j-1];
  if(e->block==ref&&e->phase==APFS_TX_METADATA){memcpy(out,e->data,r->a->block);return 0;}}
 return omap_read_ref_a(r->a,ref,out);
}
/* Assemble several mapping versions against a transaction-local evolving
 * root. Intermediate nodes remain in memory only; reachability from the final
 * root is resolved before staging so overwritten roots cannot leak blocks. */
static int tx_stage_omap_mappings_batch_a(ApfsTx*t,const u8*oldomap,u64 new_omap_paddr,u64 old_root_ref,
 u64 version_xid,const ApfsOmapInsert*insert,unsigned insert_count,u8**node_out,u64*node_oids,u64*node_refs,
 u8*node_used,unsigned per_insert,unsigned*used_total,u64*new_root){
 if(!t||!t->a||!t->entry||t->attempted||!oldomap||!insert||!insert_count||!new_omap_paddr||!old_root_ref||
    al8(oldomap+48)!=old_root_ref||new_omap_paddr==al8(oldomap+8)||new_omap_paddr==old_root_ref||!physical_range_a(t->a,new_omap_paddr,1)||
    !version_xid||version_xid<=t->a->xid||!node_out||!node_oids||!node_refs||!node_used||!used_total||!new_root||
    !per_insert||per_insert>2*APFS_DEPTH+1||insert_count>SIZE_MAX/per_insert||t->count>t->capacity)return -1;
 size_t slots=(size_t)insert_count*per_insert;if(slots>SIZE_MAX/sizeof(u8*))return -1;
 memset(node_used,0,slots);*used_total=0;*new_root=0;
 for(unsigned i=0;i<insert_count;i++){
  if(!insert[i].oid||insert[i].oid>APFS_ID_MASK||!physical_range_a(t->a,insert[i].target_block,1)||
     insert[i].target_block==new_omap_paddr||insert[i].target_block==old_root_ref||insert[i].target_block==al8(oldomap+8))return -1;
  int staged=0;for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==insert[i].target_block){
   ApfsTxEntry*e=&t->entry[j];u32 kind=al4(e->data+24);
   if(checksum_a(e->data,t->a->block)||al8(e->data+8)!=insert[i].oid||al8(e->data+16)!=version_xid)return -1;
   /* A metadata page may be either storage class: physical for trees that are
    * addressed directly, virtual for the ones an object map publishes (the
    * catalog among them). What matters is that the object map entry below names
    * a block this transaction actually writes. */
   if(e->phase==APFS_TX_METADATA)staged=1;
   /* The volume superblock is VIRTUAL (o_type 0x0d) and lives in ordinary
    * metadata: the container OMAP entry below publishes it, the checkpoint ring
    * does not carry it. */
   else if(e->phase==APFS_TX_METADATA&&kind==(APFS_OBJECT_VIRTUAL|13)&&!memcmp(e->data+32,"APSB",4))staged=1;
   else if(e->phase==APFS_TX_CHECKPOINT_DATA&&kind==(APFS_OBJECT_EPHEMERAL|13)&&!memcmp(e->data+32,"APSB",4))staged=1;
   else return -1;
  }
  if(!staged)return -1;
  for(unsigned j=0;j<i;j++)if(insert[j].oid==insert[i].oid||insert[j].target_block==insert[i].target_block)return -1;
 }
 if(t->count>=t->capacity)return -1;
 for(size_t j=0;j<slots;j++){
  if(!node_out[j]||!node_oids[j]||node_oids[j]!=node_refs[j]||!physical_range_a(t->a,node_refs[j],1)||
     node_refs[j]==new_omap_paddr||node_refs[j]==old_root_ref||node_refs[j]==al8(oldomap+8))return -1;
  for(size_t k=0;k<j;k++)if(node_refs[k]==node_refs[j]||node_out[k]==node_out[j])return -1;
  for(unsigned k=0;k<t->count;k++)if(t->entry[k].block==node_refs[j])return -1;
  for(unsigned k=0;k<insert_count;k++)if(insert[k].target_block==node_refs[j])return -1;
 }
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==new_omap_paddr)return -1;
 if(t->reserved_count){int have=0;for(unsigned j=0;j<t->reserved_count;j++)if(t->reserved[j]==new_omap_paddr)have=1;if(!have)return -1;
  for(size_t k=0;k<slots;k++){have=0;for(unsigned j=0;j<t->reserved_count;j++)if(t->reserved[j]==node_refs[k])have=1;if(!have)return -1;}}
 u8*planned=t->a->io->alloc(t->a->io->context,slots);if(!planned)return -1;memset(planned,0,slots);
 unsigned initial=t->count,reserved_initial=t->reserved_count;u64 root=old_root_ref;int rc=-1;OmapTxReader reader={t->a,t,node_out,node_refs,planned,slots,version_xid,1};
 /* A retire is a second edit over the same tree, so the two edits share the
  * caller's per-insert budget: the retire takes the upper half, the mapping keeps
  * the lower. A budget too small to split leaves room for the mapping alone, and
  * the retire is skipped rather than starved. */
 unsigned retire_slice=per_insert>=4?per_insert/2:0;
 for(unsigned i=0;i<insert_count;i++){
  size_t off=(size_t)i*per_insert;u64 next=0;int grew=0;
  if(insert[i].retired_xid&&retire_slice){
   /* Retire the superseded record before writing this one, so the object map
    * never carries the oid at two versions that both look current. The retire
    * plan gets the second half of this insert's slots; the mapping below keeps
    * the first half. */
   size_t roff=off+retire_slice;u64 rnext=0;int rgrew=0;
   if(!retire_slice||omap_retire_plan_a(t->a,root,insert[i].oid,version_xid,insert[i].retired_xid,
       omap_tx_read_ref_a,&reader,node_out+roff,node_oids+roff,node_refs+roff,planned+roff,retire_slice,&rnext,&rgrew))goto rollback;
   if(!rnext)goto rollback;
   root=rnext;
  }
  /* The mapping edit owns the lower half of the budget whether or not a retire
   * ran, so its slot layout is the same on both paths. */
  unsigned map_cap=per_insert>=4?per_insert/2:per_insert;
  if(omap_mapping_edit_plan_reader_a(t->a,root,insert[i].oid,version_xid,insert[i].target_block,
      omap_tx_read_ref_a,&reader,node_out+off,node_oids+off,node_refs+off,planned+off,
      map_cap,&next,&grew))goto rollback;
  unsigned added=0;
  for(unsigned j=0;j<per_insert;j++)if(planned[off+j]){
   u8*b=node_out[off+j];u64 p=node_refs[off+j];
   if(p==insert[i].target_block||p==new_omap_paddr||checksum_a(b,t->a->block)||al8(b+8)!=p||al8(b+16)!=version_xid||
      (al4(b+24)&0xffffu)!=(al2(b+32)&1?2:3)||al4(b+28)!=11)goto rollback;
   aw32(b+24,al4(b+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(b,t->a->block);
   if(checksum_a(b,t->a->block))goto rollback;added++;
  }
  if(!added||!next)goto rollback;root=next;(void)grew;
 }
 /* Retain only candidate nodes still referenced by the final B-tree. To test a
  * candidate, route its minimum key through the final root; an unreachable
  * intermediate root is then safely omitted from the transaction. */
 {Apfs view=*t->a;view.xid=version_xid;reader.lower_same_xid=0;
  for(size_t j=0;j<slots;j++)if(planned[j]){
   ANode n;int node_isroot=!!(al2(node_out[j]+32)&1);ARecord first;
   if(node_refs[j]==root&&!node_isroot)goto rollback;
   if(node_fields_a(&view,node_out[j],&n,16,16,node_isroot,-1,7)||record_a(&n,0,&first))goto rollback;
   if(node_refs[j]==root){node_used[j]=1;continue;}
   if(node_isroot)continue;
   u8*path[APFS_DEPTH]={0};u64 refs[APFS_DEPTH]={0};unsigned pathslots[APFS_DEPTH]={0},depth=0;
   int pr=btree_path_find_a(&view,root,1,1,16,16,first.k,first.kn,omap_key_compare_a,NULL,
       omap_tx_read_ref_a,&reader,path,refs,pathslots,APFS_DEPTH,&depth);int reachable=0;
   if(!pr)for(unsigned k=0;k<depth;k++)if(refs[k]==node_refs[j])reachable=1;
   if(!pr)btree_path_release_a(&view,path,depth);else goto rollback;
   if(reachable)node_used[j]=1;
  }
 }
 if(t->reserved_count)for(size_t j=0;j<slots;j++)if(!node_used[j])tx_unreserve_block_a(t,node_refs[j]);
 /* Standalone metadata transactions still get a complete reservation ledger;
  * when an allocator supplied one, its preselected COW reservations remain the
  * authority and were checked above. */
 if(!reserved_initial){
  for(unsigned j=0;j<insert_count;j++)if(tx_reserve_exact_a(t,insert[j].target_block))goto rollback;
  for(size_t j=0;j<slots;j++)if(node_used[j]&&tx_reserve_exact_a(t,node_refs[j]))goto rollback;
  if(tx_reserve_exact_a(t,new_omap_paddr))goto rollback;
 }
 for(size_t j=0;j<slots;j++)if(node_used[j]){
  u64 p=node_refs[j];if(p==new_omap_paddr||p==old_root_ref||tx_stage_a(t,APFS_TX_METADATA,p,node_out[j]))goto rollback;
  (*used_total)++;
 }
 if(!*used_total||tx_stage_omap_object_a(t,oldomap,new_omap_paddr,version_xid,root))goto rollback;
 *new_root=root;rc=0;goto done;
rollback:
 for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;if(!reserved_initial)t->reserved_count=0;else{for(size_t j=0;j<slots;j++)tx_unreserve_block_a(t,node_refs[j]);tx_unreserve_block_a(t,new_omap_paddr);}
 memset(node_used,0,slots);*used_total=0;*new_root=0;
done:t->a->io->free(t->a->io->context,planned);return rc;
}
static int tx_write_phase_a(ApfsTx*t,unsigned phase){
 Apfs*a=t->a;u32 sectors=a->block/512;
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].phase==phase){
  u64 at=t->entry[j].block*sectors;if(at>~(u64)0-sectors||at+sectors>a->io->sectors||a->io->write(a->io->context,at,sectors,t->entry[j].data))return -1;
 }return 0;
}
/* Restate a staged chunk bitmap as the census of the transaction's live blocks.
 * apfsck rebuilds each chunk's allocation bitmap from the objects it can reach
 * and compares it against the copy the CIB names, so the bitmap has to name
 * exactly the blocks that survive: everything the old bitmap had, plus every
 * block this transaction writes, minus every block whose old copy the
 * transaction supersedes. */
static int chunk_bitmap_restate_a(ApfsTx*t,u64 bitmap_paddr,const u8*old_bitmap,
 u64 chunk_addr,u32 chunk_blocks,const u64*superseded,unsigned superseded_count,u32*free_out){
 if(!t||!t->a||!t->entry||!old_bitmap||!bitmap_paddr||!chunk_blocks||!free_out)return -1;
 u8*page=NULL;
 for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==bitmap_paddr&&t->entry[e].phase==APFS_TX_METADATA){page=t->entry[e].data;break;}
 if(!page)return -1;
 memcpy(page,old_bitmap,t->a->block);
 for(unsigned k=0;k<superseded_count;k++){
  u64 b=superseded[k];
  if(!b||b<chunk_addr||b-chunk_addr>=chunk_blocks)continue;
  u64 l=b-chunk_addr;page[l>>3]&=(u8)~(1u<<(l&7));
 }
 u32 used=0;
 for(u32 i=0;i<chunk_blocks;i++)if(page[i>>3]&(1u<<(i&7)))used++;
 for(unsigned e=0;e<t->count;e++){
  u64 b=t->entry[e].block;
  if(t->entry[e].phase>=APFS_TX_PUBLISH||b<chunk_addr||b-chunk_addr>=chunk_blocks)continue;
  u64 l=b-chunk_addr;page[l>>3]|=(u8)(1u<<(l&7));
 }
 used=0;for(u32 i=0;i<chunk_blocks;i++)if(page[i>>3]&(1u<<(i&7)))used++;
 *free_out=chunk_blocks-used;return 0;
}
/* Rewrite a staged chunk bitmap from the transaction's own ledger: every block
 * the transaction writes is live, every block it names as superseded is not,
 * and everything the old bitmap still claims it also keeps. apfsck rebuilds the
 * bitmap from the objects it reaches, so a stale bit reads as an allocation no
 * object owns and a missing bit as a block that is never marked. The caller
 * hands over the blocks whose old copies this transaction replaces. */
static int chunk_bitmap_sync_a(ApfsTx*t,u64 bitmap_paddr,const u8*sm,
 const u64*superseded,unsigned superseded_count){
 if(!t||!t->a||!t->entry||!bitmap_paddr||!sm)return -1;
 u8*page=NULL;
 for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==bitmap_paddr&&t->entry[e].phase==APFS_TX_METADATA){page=t->entry[e].data;break;}
 if(!page)return -1;
 /* Spaceman declares two block ranges that belong to the container no matter
  * which copy is current: the allocation-bitmap copies and the internal pool
  * itself. apfsck marks every block of both as used, so a bitmap that leaves
  * them clear can never match. */
 {const u64 bm_base=al8(sm+168),bm_blocks=al4(sm+164);
  const u64 ip_base=al8(sm+176),ip_blocks=al8(sm+152);
  for(u64 b=bm_base;b<bm_base+bm_blocks&&b<t->a->blocks;b++)page[b>>3]|=(u8)(1u<<(b&7));
  for(u64 b=ip_base;b<ip_base+ip_blocks&&b<t->a->blocks;b++)page[b>>3]|=(u8)(1u<<(b&7));}
 for(unsigned k=0;k<superseded_count;k++){
  u64 b=superseded[k];if(!b||b>=t->a->blocks)continue;
  page[b>>3]&=(u8)~(1u<<(b&7));
 }
 for(unsigned e=0;e<t->count;e++){
  u64 b=t->entry[e].block;if(t->entry[e].phase>=APFS_TX_PUBLISH||b>=t->a->blocks)continue;
  page[b>>3]|=(u8)(1u<<(b&7));
 }
 return 0;
}
/* Bring the CIB's per-chunk free count and the Spaceman's device total back in
 * step with a chunk bitmap this transaction just synced: apfsck recounts both
 * and reports a mismatch against either. */
static int chunk_ledger_a(ApfsTx*t,u64 cib_paddr,const u8*old_sm,size_t sm_bytes,unsigned chunk_index){
 if(!t||!t->a||!t->entry||!cib_paddr||!old_sm||sm_bytes!=t->a->block)return -1;
 for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==cib_paddr&&t->entry[e].phase==APFS_TX_METADATA){
  u8*cib=t->entry[e].data;const u32 n=al4(cib+36);u64 sum=0;
  /* Each chunk's free count is the number of clear bits in its own bitmap, so
   * it has to be recounted here, not merely carried over: the bitmap this
   * transaction publishes is a fresh census. */
  for(u32 c=0;c<n;c++){
   const u64 base=40+(u64)c*32;
   const u64 bmap_paddr=al8(cib+base+24);
   const u32 blocks=al4(cib+base+16);
   if(!blocks)continue;
   if(bmap_paddr){
    const u8*page=NULL;
    for(unsigned f=0;f<t->count;f++)if(t->entry[f].block==bmap_paddr&&t->entry[f].phase<APFS_TX_PUBLISH)page=t->entry[f].data;
    if(!page)return -1;
    u32 used=0;for(u32 i=0;i<blocks;i++)if(page[i>>3]&(1u<<(i&7)))used++;
    aw32(cib+base+20,blocks-used);}
   sum+=al4(cib+base+20);}
  checksum_set_a(cib,t->a->block);
  /* The device total lives in the Spaceman, which the transaction stages as
   * checkpoint data alongside the other ephemeral objects. Pick it out by its
   * object type: the reaper is checkpoint data too and has a different layout. */
  for(unsigned f=0;f<t->count;f++)if(t->entry[f].phase==APFS_TX_CHECKPOINT_DATA&&
      al4(t->entry[f].data+24)==(APFS_OBJECT_EPHEMERAL|5)){
   aw64(t->entry[f].data+72,sum);checksum_set_a(t->entry[f].data,t->a->block);break;}
  (void)chunk_index;return 0;}
 return -1;
}
static int tx_commit_a(ApfsTx*t){
 if(!t||!t->a||!t->entry||t->attempted||t->reserved_count>t->reserved_capacity)return APFS_TX_FAILED;unsigned maps=0,publish=0;
 /* Planning phase reservations exist to keep allocators from handing the same
  * block out twice. Several are deliberately conservative: a metadata run is
  * reserved whole and only its head is used, and OID cursors reserve blocks
  * that a smaller plan ends up not needing. Publishing a reservation would only
  * be meaningful for a block that gets written, and the phases below never
  * touch an orphan, so drop them here instead of failing the commit. */

 /* A planning reservation exists to keep allocators from handing the same block
  * out twice: a metadata run is reserved whole and only its head gets written.
  * A reservation nothing writes cannot be published, so drop it here rather
  * than fail -- but only when the transaction does write something, so that a
  * caller staging nothing still sees its inconsistency reported. */
 {unsigned keep=0,staged_any=0;
  for(unsigned i=0;i<t->reserved_count;i++){
   int staged=0;
   for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==t->reserved[i]&&t->entry[j].phase<APFS_TX_PUBLISH){staged=1;break;}
   if(staged)t->reserved[keep++]=t->reserved[i];
  }
  for(unsigned j=0;j<t->count;j++)if(t->entry[j].phase<APFS_TX_PUBLISH)staged_any=1;
  if(!staged_any&&keep!=t->reserved_count)return APFS_TX_FAILED;
  t->reserved_count=keep;}
 for(unsigned j=0;j<t->count;j++){maps+=t->entry[j].phase==APFS_TX_CHECKPOINT_MAP;publish+=t->entry[j].phase==APFS_TX_PUBLISH;}
 for(unsigned i=0;i<t->reserved_count;i++){
  int staged=0;if(!physical_range_a(t->a,t->reserved[i],1))return APFS_TX_FAILED;
  for(unsigned j=0;j<i;j++)if(t->reserved[j]==t->reserved[i])return APFS_TX_FAILED;
  for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==t->reserved[i]&&t->entry[j].phase<APFS_TX_PUBLISH)staged=1;
  if(!staged)return APFS_TX_FAILED;
 }
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].phase<APFS_TX_PUBLISH){
  int reserved=0;for(unsigned k=0;k<t->reserved_count;k++)if(t->reserved[k]==t->entry[j].block)reserved=1;
  if(!reserved)return APFS_TX_FAILED;
 }
 if(!maps||publish!=1)return APFS_TX_FAILED;t->attempted=1;
 for(unsigned p=APFS_TX_FILE_DATA;p<=APFS_TX_CHECKPOINT_DATA;p++)if(tx_write_phase_a(t,p))return APFS_TX_FAILED;
 if(t->a->io->flush(t->a->io->context))return APFS_TX_FAILED;
 if(tx_write_phase_a(t,APFS_TX_CHECKPOINT_MAP)||t->a->io->flush(t->a->io->context))return APFS_TX_FAILED;
 if(tx_write_phase_a(t,APFS_TX_PUBLISH))return APFS_TX_UNCERTAIN;
 if(t->a->io->flush(t->a->io->context))return APFS_TX_UNCERTAIN;t->committed=1;return 0;
}
typedef struct {u32 type,subtype,size;u64 fs_oid,oid,paddr;} ApfsCheckpointMapping;
typedef struct {u32 desc_start,desc_next,desc_len,data_start,data_next,data_len;} ApfsCheckpointPlan;
#define APFS_CHECKPOINT_MAP_LAST 1u
static int checkpoint_map_blocks_a(Apfs*a,unsigned mappings,unsigned*out){
 if(!a||!out||!mappings||a->block<4096)return -1;u32 capacity=(a->block-40)/40;if(!capacity)return -1;
 u64 blocks=((u64)mappings+capacity-1)/capacity;if(blocks>UINT32_MAX)return -1;*out=(unsigned)blocks;return 0;
}
static int checkpoint_map_build_a(Apfs*a,u64 paddr,u64 xid,const ApfsCheckpointMapping*maps,unsigned count,
 int last,u8*out){
 if(!a||!a->io||!maps||!out||!paddr||!xid||!count||count>(a->block-40)/40||!physical_range_a(a,paddr,1))return -1;
 for(unsigned j=0;j<count;j++){
  const ApfsCheckpointMapping*m=&maps[j];unsigned type=m->type&0xffffu;
  /* The volume superblock is VIRTUAL metadata the container OMAP publishes; every
   * other checkpoint map entry is an ephemeral. Both are legal in a map block. */
  if(m->type!=(APFS_OBJECT_EPHEMERAL|type)||
     (type!=2&&type!=3&&type!=5&&type!=13&&type!=17&&type!=18)||
     (m->subtype&0xc0000000u)||!m->oid||!m->size||m->size%a->block||
     !physical_range_a(a,m->paddr,m->size/a->block))return -1;
  for(unsigned k=0;k<j;k++)if(maps[k].paddr==m->paddr||
      (maps[k].fs_oid==m->fs_oid&&maps[k].oid==m->oid))return -1;
 }
 memset(out,0,a->block);aw64(out+8,paddr);aw64(out+16,xid);aw32(out+24,APFS_OBJECT_PHYSICAL|12);aw32(out+28,0);
 aw32(out+32,last?APFS_CHECKPOINT_MAP_LAST:0);aw32(out+36,count);
 for(unsigned j=0;j<count;j++){u8*r=out+40+j*40;const ApfsCheckpointMapping*m=&maps[j];aw32(r,m->type);aw32(r+4,m->subtype);aw32(r+8,m->size);aw32(r+12,0);aw64(r+16,m->fs_oid);aw64(r+24,m->oid);aw64(r+32,m->paddr);}
 checksum_set_a(out,a->block);return checksum_a(out,a->block);
}
static int tx_stage_checkpoint_maps_a(ApfsTx*t,const ApfsCheckpointPlan*p,u64 desc_base,
 u32 desc_blocks,u64 xid,const ApfsCheckpointMapping*maps,unsigned count){
 if(!t||!t->a||!p||!maps||!count||!desc_base||!desc_blocks||p->desc_start>=desc_blocks||p->desc_len<2||
    p->desc_len>desc_blocks||p->desc_next>=desc_blocks||desc_base>~(u64)0-desc_blocks)return -1;
 if((u32)(((u64)p->desc_start+p->desc_len)%desc_blocks)!=p->desc_next)return -1;
 unsigned expected;if(checkpoint_map_blocks_a(t->a,count,&expected)||expected!=p->desc_len-1)return -1;
 u8*page=t->a->io->alloc(t->a->io->context,t->a->block);if(!page)return -1;int rc=-1;
 unsigned reserved_before=t->reserved_count,cap=(t->a->block-40)/40,at=0;
 for(unsigned i=0;i<count;i++)if(!maps[i].size||maps[i].size%t->a->block||
    !physical_range_a(t->a,maps[i].paddr,maps[i].size/t->a->block))goto done;
 for(unsigned i=0;i<count;i++)for(u64 b=0;b<maps[i].size/t->a->block;b++)
  if(tx_reserve_exact_a(t,maps[i].paddr+b))goto done;
 for(unsigned j=0;j<expected;j++){
  unsigned n=MIN(cap,count-at);u64 block=desc_base+((u64)p->desc_start+j)%desc_blocks;
  if(!physical_range_a(t->a,block,1)||tx_reserve_exact_a(t,block)||
     checkpoint_map_build_a(t->a,block,xid,maps+at,n,j+1==expected,page)||
     tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,block,page)){if(!physical_range_a(t->a,block,1))if(checkpoint_map_build_a(t->a,block,xid,maps+at,n,j+1==expected,page))if(tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,block,page))goto done;}
  at+=n;
 }
 rc=at==count?0:-1;
done:if(rc)t->reserved_count=reserved_before;t->a->io->free(t->a->io->context,page);return rc;
}
/* Allocate one internal-pool data block while copy-on-writing every IP bitmap
 * touched by caller-supplied COW reservations, the allocation, or replacement
 * bitmap pages. All replacement slots are removed from the old free-list before any
 * superseded slot is appended, so this transaction cannot recycle old pages. */
static int spaceman_ip_alloc_cow_a(Apfs*a,const u8*old_sm,size_t sm_bytes,
 const u8*old_bitmaps,size_t bitmaps_bytes,unsigned bitmap_index,u64 xid,
 const u64*reserved,unsigned reserved_count,
 u8*new_sm,u8*new_bitmaps,ApfsIpAllocation*out){
 enum {SM_IP_BLOCKS=152,SM_IP_BM_SIZE=160,SM_IP_BM_COUNT=164,SM_IP_BM_BASE=168,SM_IP_BASE=176,
       /* sm_fq[APFS_SFQ_COUNT=3] spans 0xC8..0x140 (40 bytes each), so these
        * fields follow it. mkapfs confirms the array base: BITMAP_XID_OFF is
        * 0x150, which is where the xid/bitmap/next arrays begin. */
       SM_IP_FREE_HEAD=320,SM_IP_FREE_TAIL=322,SM_IP_XID_OFF=324,SM_IP_BITMAP_OFF=328,
       SM_IP_FREE_NEXT_OFF=332,SM_STRUCT_SIZE=340,SM_FIXED_SIZE=344,SM_ARRAYS_MIN=336};
 if(!a||!a->io||!a->io->alloc||!a->io->free||!a->block||!old_sm||!old_bitmaps||!reserved||!reserved_count||reserved_count>4096||!new_sm||!new_bitmaps||!out||
    old_sm==new_sm||old_bitmaps==new_bitmaps||sm_bytes!=a->block||checksum_a(old_sm,sm_bytes)||
    al4(old_sm+24)!=(APFS_OBJECT_EPHEMERAL|5)||al4(old_sm+32)!=a->block||
    al4(old_sm+36)!=(u64)a->block*8||!al8(old_sm+16)||xid<=al8(old_sm+16)||
    al4(old_sm+SM_STRUCT_SIZE)>sm_bytes)return -1;
 u64 ip_count=al8(old_sm+SM_IP_BLOCKS),ip_bm_base=al8(old_sm+SM_IP_BM_BASE),ip_base=al8(old_sm+SM_IP_BASE);
 u32 bm_count_raw=al4(old_sm+SM_IP_BM_COUNT),bm_count=bm_count_raw&0x7fffffffu,bm_size=al4(old_sm+SM_IP_BM_SIZE);
 u64 bits_per_bitmap=(u64)a->block*8;
 if((ip_count>>63)||(bm_count_raw&0x80000000u)||!ip_count||ip_count>a->blocks||!bm_count||bm_count>0xfffeu||
    !bm_size||bm_size>0xfffeu||bm_size>bm_count||bitmap_index>=bm_size||
    bm_size!=ip_count/bits_per_bitmap+(ip_count%bits_per_bitmap!=0)||
    !arange(ip_base,ip_count,a->blocks)||!arange(ip_bm_base,bm_count,a->blocks)||
    bm_size>SIZE_MAX/a->block||bitmaps_bytes!=(size_t)bm_size*a->block)return -1;
 u32 xid_off=al4(old_sm+SM_IP_XID_OFF),bitmap_off=al4(old_sm+SM_IP_BITMAP_OFF),next_off=al4(old_sm+SM_IP_FREE_NEXT_OFF);
 u64 xid_bytes=(u64)bm_size*8,bitmap_bytes=(u64)bm_size*2,next_bytes=(u64)bm_count*2;
 u64 arrays_min=(u64)SM_ARRAYS_MIN;
 if(xid_off<arrays_min||bitmap_off<arrays_min||next_off<arrays_min||
    !arange(xid_off,xid_bytes,sm_bytes)||!arange(bitmap_off,bitmap_bytes,sm_bytes)||!arange(next_off,next_bytes,sm_bytes)||
    ((u64)xid_off<((u64)bitmap_off+bitmap_bytes)&&(u64)bitmap_off<((u64)xid_off+xid_bytes))||
    ((u64)xid_off<((u64)next_off+next_bytes)&&(u64)next_off<((u64)xid_off+xid_bytes))||
    ((u64)bitmap_off<((u64)next_off+next_bytes)&&(u64)next_off<((u64)bitmap_off+bitmap_bytes))||
    (al4(old_sm+144)&~1u)||al4(old_sm+148)!=16)return -1;
 for(unsigned i=0;i<reserved_count;i++){
  if(!physical_range_a(a,reserved[i],1))return -1;
  for(unsigned j=0;j<i;j++)if(reserved[j]==reserved[i])return -1;
 }
 size_t state_bytes=(size_t)bm_size*3+(size_t)bm_count*4;
 if(state_bytes<(size_t)bm_size*3)return -1;
 u8*state=a->io->alloc(a->io->context,state_bytes);if(!state)return -1;
 if(bitmaps_bytes>SIZE_MAX-sm_bytes){a->io->free(a->io->context,state);return -1;}
 u8*scratch=a->io->alloc(a->io->context,sm_bytes+bitmaps_bytes);if(!scratch){a->io->free(a->io->context,state);return -1;}
 u8*work_sm=scratch,*work_bitmaps=scratch+sm_bytes;
 u8*dirty=state,*used_slots=dirty+bm_size;size_t slot_off=((size_t)bm_size+bm_count+1)&~(size_t)1;
 u16*slot_for=(u16*)(state+slot_off),*queue=slot_for+bm_size;
 memset(state,0,state_bytes);for(u32 i=0;i<bm_size;i++)slot_for[i]=0xffffu;
 memcpy(work_bitmaps,old_bitmaps,bitmaps_bytes);memcpy(work_sm,old_sm,sm_bytes);
 u64 sm_xid=al8(old_sm+16);u16 head=al2(old_sm+SM_IP_FREE_HEAD),tail=al2(old_sm+SM_IP_FREE_TAIL);
 if(head>=bm_count||tail>=bm_count)goto fail;
 u32 queue_count=0;u16 q=head;
 for(;;){
  if(q>=bm_count||queue_count>=bm_count||used_slots[q])goto fail;
  used_slots[q]=1;queue[queue_count++]=q;
  u16 next=al2(old_sm+next_off+(u64)q*2);
  if(q==tail){if(next!=0xffffu)goto fail;break;}
  if(next==0xffffu)goto fail;q=next;
 }
 for(u32 i=0;i<bm_size;i++){
  u64 bxid=al8(old_sm+xid_off+(u64)i*8);u16 slot=al2(old_sm+bitmap_off+(u64)i*2);
  if(bxid>sm_xid||slot>=bm_count||used_slots[slot])goto fail;
  used_slots[slot]=1;
  /* mkapfs puts the IP bitmap blocks *before* the pool (ip_base =
   * IP_BMAP_BASE + ip_bmap_blocks), so ip_bm_base+slot usually lands outside
   * [ip_base,ip_base+ip_count) and owns no pool bit. Only a bitmap block that
   * falls inside the pool is tracked by the IP bitmap; skip the rest. */
  u64 paddr=ip_bm_base+slot;
  if(paddr>=ip_base&&paddr-ip_base<ip_count){
   u64 global=paddr-ip_base;u32 owner=(u32)(global/bits_per_bitmap);u64 local=global%bits_per_bitmap;
   const u8*bm=old_bitmaps+(size_t)owner*a->block;
   if(!(bm[local>>3]&(1u<<(local&7))))goto fail;}
 }
 dirty[bitmap_index]=1;
 for(unsigned i=0;i<reserved_count;i++)if(reserved[i]>=ip_base&&reserved[i]-ip_base<ip_count){
  u64 bit=reserved[i]-ip_base;u32 owner=(u32)(bit/bits_per_bitmap);if(owner>=bm_size)goto fail;dirty[owner]=1;
 }
 u32 pop_count=0,dirty_count=0;
 for(;;){int added=0;
  for(u32 i=0;i<bm_size;i++)if(dirty[i]&&slot_for[i]==0xffffu){
   if(pop_count>=queue_count)goto fail;
   u16 slot=queue[pop_count++];slot_for[i]=slot;dirty_count++;
   u64 paddr=ip_bm_base+slot;
   if(paddr>=ip_base&&paddr-ip_base<ip_count){
    u32 owner=(u32)((paddr-ip_base)/bits_per_bitmap);if(owner>=bm_size)goto fail;
    if(!dirty[owner]){dirty[owner]=1;added=1;}}
  }
  if(!added){int pending=0;for(u32 i=0;i<bm_size;i++)if(dirty[i]&&slot_for[i]==0xffffu){pending=1;break;}
   if(!pending)break;
  }
 }
 /* Reserve every replacement bitmap page in the bitmap segment that owns it. */
 for(u32 i=0;i<bm_size;i++)if(dirty[i]){
  u64 paddr=ip_bm_base+slot_for[i];
  if(paddr>=ip_base&&paddr-ip_base<ip_count){
   u64 global=paddr-ip_base;u32 owner=(u32)(global/bits_per_bitmap);u64 local=global%bits_per_bitmap;
   if(owner>=bm_size)goto fail;u8*bm=work_bitmaps+(size_t)owner*a->block;u8 mask=(u8)(1u<<(local&7));
   if(bm[local>>3]&mask)goto fail;bm[local>>3]|=mask;}
 }
 for(unsigned i=0;i<reserved_count;i++)if(reserved[i]>=ip_base&&reserved[i]-ip_base<ip_count){
  u64 global=reserved[i]-ip_base;u32 owner=(u32)(global/bits_per_bitmap);u64 local=global%bits_per_bitmap;
  if(owner>=bm_size)goto fail;u8*bm=work_bitmaps+(size_t)owner*a->block;u8 mask=(u8)(1u<<(local&7));
  if(bm[local>>3]&mask)goto fail;bm[local>>3]|=mask;
 }
 /* Release the pool blocks this transaction supersedes. A copy-on-write replaces
  * the old internal-pool object, so the old block is free again and must not keep
  * claiming a bit: the pool bitmap is compared, bit for bit, against the pool
  * objects that are actually reachable from the new checkpoint. */

 u64 target_base=(u64)bitmap_index*bits_per_bitmap,target_limit=MIN(bits_per_bitmap,ip_count-target_base),bit=0;
 u64 allocated=0;
 u8*target_bm=work_bitmaps+(size_t)bitmap_index*a->block;
 {
  while(bit<target_limit&&(target_bm[bit>>3]&(1u<<(bit&7))))bit++;
  if(bit==target_limit)goto fail;
  allocated=target_base+bit;if(ip_base>~(u64)0-allocated||!physical_range_a(a,ip_base+allocated,1))goto fail;
  target_bm[bit>>3]|=(u8)(1u<<(bit&7));
  out->block=ip_base+allocated;out->bitmap_index=bitmap_index;out->bitmap_paddr=ip_bm_base+slot_for[bitmap_index];
 }
 /* Pop all chosen replacement slots first, then append old slots at the tail. */
 for(u32 i=0;i<pop_count;i++)aw16(work_sm+next_off+(u64)queue[i]*2,0xffffu);
 u16 new_head=pop_count<queue_count?queue[pop_count]:0xffffu;
 u16 new_tail=pop_count<queue_count?tail:0xffffu;
 for(u32 i=0;i<bm_size;i++)if(dirty[i]){
  u16 old_slot=al2(old_sm+bitmap_off+(u64)i*2);
  if(new_head==0xffffu)new_head=old_slot;else aw16(work_sm+next_off+(u64)new_tail*2,old_slot);
  new_tail=old_slot;aw16(work_sm+next_off+(u64)old_slot*2,0xffffu);
  aw16(work_sm+bitmap_off+(u64)i*2,slot_for[i]);aw64(work_sm+xid_off+(u64)i*8,xid);
 }
 aw16(work_sm+SM_IP_FREE_HEAD,new_head);aw16(work_sm+SM_IP_FREE_TAIL,new_tail);aw64(work_sm+16,xid);checksum_set_a(work_sm,sm_bytes);
 if(checksum_a(work_sm,sm_bytes))goto fail;
 for(u32 i=0;i<bm_size;i++)if(dirty[i]){
  u64 paddr=ip_bm_base+slot_for[i];if(!physical_range_a(a,paddr,1))goto fail;
 }
 /* The internal pool's allocation bitmap is a census of the pool objects the
  * next checkpoint can reach -- the CAB, the CIB and the chunk bitmap -- and
  * apfsck rebuilds it that way and compares byte for byte. A block that a
  * superseded copy used to occupy must not keep a bit, or the pool reads as
  * holding allocations no reachable object owns. Restate the census from the
  * surviving set: the caller names its CIB/CAB, the rest is what this step has
  * just chosen. */
 memcpy(new_sm,work_sm,sm_bytes);memcpy(new_bitmaps,work_bitmaps,bitmaps_bytes);
 out->bitmap_paddr=ip_bm_base+slot_for[bitmap_index];out->bitmap_index=bitmap_index;out->bitmap_count=dirty_count;
 a->io->free(a->io->context,scratch);a->io->free(a->io->context,state);return 0;
fail:a->io->free(a->io->context,scratch);a->io->free(a->io->context,state);return -1;
}
/* Choose a whole transaction's internal-pool block set from the current IP
 * bitmap/free-queue snapshot. Selection is read-only; caller passes the final
 * ledger to spaceman_ip_alloc_cow_a once, which atomically marks every choice. */
static int tx_reserve_ip_blocks_a(ApfsTx*t,const u8*sm,size_t sm_bytes,const u8*bitmaps,size_t bitmap_bytes,
 unsigned bitmap_index,u64 xid,unsigned want,u64*out){
 enum {IP_BLOCKS=152,BM_SIZE=160,BM_COUNT=164,BM_BASE=168,IP_BASE=176,
       FREE_HEAD=320,FREE_TAIL=322,XID_OFF=324,BITMAP_OFF=328,NEXT_OFF=332,STRUCT_SIZE=340};
 if(!t||!t->a||!t->entry||!t->reserved||t->attempted||!sm||!bitmaps||!out||!want||
    !t->a->io->alloc||!t->a->io->free||t->reserved_count>t->reserved_capacity||
    want>t->reserved_capacity-t->reserved_count||want>SIZE_MAX/sizeof(u64)||sm_bytes!=t->a->block||
    checksum_a(sm,sm_bytes)||al4(sm+24)!=(APFS_OBJECT_EPHEMERAL|5)||al4(sm+32)!=t->a->block||
    al4(sm+36)!=(u64)t->a->block*8||!xid||xid<=al8(sm+16)||xid<=t->a->xid||
    al4(sm+STRUCT_SIZE)>sm_bytes)return -1;
 u64 count=al8(sm+IP_BLOCKS),bm_base=al8(sm+BM_BASE),base=al8(sm+IP_BASE),bits=(u64)t->a->block*8;
 u32 nslots=al4(sm+BM_COUNT),nbitmaps=al4(sm+BM_SIZE),xoff=al4(sm+XID_OFF),boff=al4(sm+BITMAP_OFF),noff=al4(sm+NEXT_OFF);
 if(!count||count>t->a->blocks||!nslots||nslots>0xfffeu||!nbitmaps||nbitmaps>nslots||
    nbitmaps!=count/bits+(count%bits!=0)||bitmap_index>=nbitmaps||!arange(base,count,t->a->blocks)||
    !arange(bm_base,nslots,t->a->blocks)||nbitmaps>SIZE_MAX/t->a->block||bitmap_bytes!=(size_t)nbitmaps*t->a->block)return -1;
 u64 xb=(u64)nbitmaps*8,bb=(u64)nbitmaps*2,nb=(u64)nslots*2,arrays_min=336;   /* mkapfs: arrays start at 0x150 */
 if(xoff<arrays_min||boff<arrays_min||noff<arrays_min||!arange(xoff,xb,sm_bytes)||!arange(boff,bb,sm_bytes)||!arange(noff,nb,sm_bytes)||
   ((u64)xoff<boff+bb&&(u64)boff<xoff+xb)||((u64)xoff<noff+nb&&(u64)noff<xoff+xb)||((u64)boff<noff+nb&&(u64)noff<boff+bb))return -1;
 u8*slot_used=t->a->io->alloc(t->a->io->context,nslots);u64*chosen=t->a->io->alloc(t->a->io->context,(size_t)want*sizeof(u64));
 if(!slot_used||!chosen){if(slot_used)t->a->io->free(t->a->io->context,slot_used);if(chosen)t->a->io->free(t->a->io->context,chosen);return -1;}
 memset(slot_used,0,nslots);int rc=-1;u16 head=al2(sm+FREE_HEAD),tail=al2(sm+FREE_TAIL);u32 qcount=0;u16 q=head;
 if(head>=nslots||tail>=nslots)goto done;
 for(;;){if(q>=nslots||qcount>=nslots||slot_used[q])goto done;slot_used[q]=1;qcount++;
  u16 next=al2(sm+noff+(u64)q*2);if(q==tail){if(next!=0xffffu)goto done;break;}if(next==0xffffu)goto done;q=next;}
 for(u32 i=0;i<nbitmaps;i++){
  u64 bxid=al8(sm+xoff+(u64)i*8);u16 slot=al2(sm+boff+(u64)i*2);
  if(bxid>al8(sm+16)||slot>=nslots||slot_used[slot])goto done;slot_used[slot]=1;
  /* The referenced block is bm_base+slot. mkapfs places the IP bitmap blocks
   * *before* the pool (ip_base = IP_BMAP_BASE + ip_bmap_blocks), so such a
   * block lies outside [base,base+count). Only when it does fall inside the
   * pool is it addressable by a bit of some bitmap page, and only then can we
   * require that bit to be set. */
  u64 p=bm_base+slot;
  if(p<base||p-base>=count)continue;
  {u64 pos=p-base;u32 owner=(u32)(pos/bits);u64 local=pos%bits;
   if(owner>=nbitmaps||!((bitmaps+(size_t)owner*t->a->block)[local>>3]&(1u<<(local&7))))goto done;}
 }
 unsigned found=0;
 for(u64 pos=0;pos<count&&found<want;pos++){
  u32 owner=(u32)(pos/bits);u64 local=pos%bits;const u8*bm=bitmaps+(size_t)owner*t->a->block;
  if(bm[local>>3]&(1u<<(local&7)))continue;u64 p=base+pos;int blocked=0;
  if(p>=bm_base&&p-bm_base<nslots&&slot_used[p-bm_base])blocked=1;if(blocked)continue;
  for(unsigned j=0;j<t->reserved_count;j++)if(t->reserved[j]==p){blocked=1;break;}
  for(unsigned j=0;j<t->count&&!blocked;j++)if(t->entry[j].block==p)blocked=1;
  for(unsigned j=0;j<found&&!blocked;j++)if(chosen[j]==p)blocked=1;
  if(!blocked)chosen[found++]=p;
 }
 if(found!=want)goto done;
 for(unsigned i=0;i<want;i++){t->reserved[t->reserved_count++]=chosen[i];out[i]=chosen[i];}rc=0;
done:t->a->io->free(t->a->io->context,slot_used);t->a->io->free(t->a->io->context,chosen);return rc;
}
/* Reserve worst-case OMAP path nodes plus the replacement OMAP object from the
 * IP pool. Unused path-node reservations are released by the batch editor once
 * it knows the final reachable set. */
static int tx_reserve_omap_blocks_ip_a(ApfsTx*t,const u8*sm,size_t sm_bytes,const u8*bitmaps,size_t bitmap_bytes,
 unsigned bitmap_index,u64 xid,unsigned insert_count,unsigned per_insert,u64*new_omap,u64*node_oids,u64*node_refs){
 if(!t||!t->a||!insert_count||!per_insert||insert_count>(~(unsigned)0-1)/per_insert||!new_omap||!node_oids||!node_refs)return -1;
 unsigned slots=insert_count*per_insert;u64*blocks=t->a->io->alloc(t->a->io->context,(size_t)(slots+1)*sizeof(u64));if(!blocks)return -1;
 unsigned saved=t->reserved_count;int rc=-1;
 if(tx_reserve_ip_blocks_a(t,sm,sm_bytes,bitmaps,bitmap_bytes,bitmap_index,xid,slots+1,blocks))goto done;
 for(unsigned i=0;i<slots;i++){if(blocks[i]>APFS_ID_MASK)goto rollback;node_oids[i]=node_refs[i]=blocks[i];}
 if(blocks[slots]>APFS_ID_MASK)goto rollback;*new_omap=blocks[slots];rc=0;goto done;
rollback:t->reserved_count=saved;
done:t->a->io->free(t->a->io->context,blocks);return rc;
}
static int tx_stage_omap_mappings_batch_ip_a(ApfsTx*t,const u8*oldomap,u64 old_root_ref,
 const u8*sm,size_t sm_bytes,const u8*bitmaps,size_t bitmap_bytes,unsigned bitmap_index,u64 version_xid,
 const ApfsOmapInsert*insert,unsigned insert_count,u8**node_out,u64*node_oids,u64*node_refs,u8*node_used,
 unsigned per_insert,unsigned*used_total,u64*new_omap,u64*new_root){
 if(!t)return -1;unsigned saved=t->reserved_count;
 if(tx_reserve_omap_blocks_ip_a(t,sm,sm_bytes,bitmaps,bitmap_bytes,bitmap_index,version_xid,
       insert_count,per_insert,new_omap,node_oids,node_refs))return -1;
 if(tx_stage_omap_mappings_batch_a(t,oldomap,*new_omap,old_root_ref,version_xid,insert,insert_count,
       node_out,node_oids,node_refs,node_used,per_insert,used_total,new_root)){
  t->reserved_count=saved;*new_omap=0;return -1;
 }
 return 0;
}
typedef struct {u64 block,cib_paddr,cab_paddr,bitmap_paddr;unsigned cib_index,chunk_index,used_cab,allocated_count;} ApfsChunkAllocation;
/* Copy-on-write allocate one contiguous run within a main-device chunk. All
 * replacement metadata addresses must already be reserved by the IP planner. */
static int spaceman_chunk_alloc_run_cow_a(Apfs*a,const u8*spaceman,size_t sm_bytes,
 unsigned cib_index,unsigned chunk_index,const u8*old_cib,const u8*old_cab,const u8*old_bitmap,
 unsigned wanted,u64*allocated_blocks,u64 new_cib_paddr,u64 new_cab_paddr,u64 new_bitmap_paddr,u64 xid,
 u8*new_sm,u8*new_cib,u8*new_cab,u8*new_bitmap,ApfsChunkAllocation*out){
 enum {SM_DEV=48,SM_FREE_COUNT=72,SM_ADDR_OFFSET=80,SM_BLOCKS_PER_CHUNK=36,SM_CHUNKS_PER_CIB=40,SM_CIBS_PER_CAB=44,
       SM_STRUCT_SIZE=340,SM_DATAZONE_END=2496,CIB_HEAD=40,CAB_HEAD=40,CI_SIZE=32};
 if(!a||!a->io||!a->io->alloc||!a->io->free||!spaceman||!old_cib||!new_sm||!new_cib||!new_bitmap||!out||!wanted||!allocated_blocks||
    sm_bytes!=a->block||new_sm==spaceman||new_cib==old_cib||new_bitmap==old_bitmap||
    checksum_a(spaceman,sm_bytes)||al4(spaceman+24)!=(APFS_OBJECT_EPHEMERAL|5)||
    al4(spaceman+32)!=a->block||al4(spaceman+SM_STRUCT_SIZE)>sm_bytes||
    !xid||al8(spaceman+16)!=xid||xid<=a->container_xid||!physical_range_a(a,new_cib_paddr,1)||
    !physical_range_a(a,new_bitmap_paddr,1)||new_cib_paddr==new_bitmap_paddr)return -1;
 u32 bpc=al4(spaceman+SM_BLOCKS_PER_CHUNK),chunks_per_cib=al4(spaceman+SM_CHUNKS_PER_CIB),cibs_per_cab=al4(spaceman+SM_CIBS_PER_CAB);
 u64 dev_blocks=al8(spaceman+SM_DEV),dev_chunks=al8(spaceman+SM_DEV+8);u32 cib_count=al4(spaceman+SM_DEV+16),cab_count=al4(spaceman+SM_DEV+20);
 u64 dev_free=al8(spaceman+SM_FREE_COUNT);u32 addr_off=al4(spaceman+SM_ADDR_OFFSET);
 if(!bpc||bpc!=(u64)a->block*8||!chunks_per_cib||chunks_per_cib!=(a->block-CIB_HEAD)/CI_SIZE||
    !cibs_per_cab||cibs_per_cab!=(a->block-CAB_HEAD)/8||!dev_blocks||dev_blocks>a->blocks||
    dev_chunks!=dev_blocks/bpc+(dev_blocks%bpc!=0)||!cib_count||cib_count!=dev_chunks/chunks_per_cib+(dev_chunks%chunks_per_cib!=0)||
    cib_index>=cib_count||chunk_index>=chunks_per_cib||!dev_free)return -1;
 u64 expected_cabs=cib_count/cibs_per_cab+(cib_count%cibs_per_cab!=0);if(expected_cabs==1)expected_cabs=0;
 if(cab_count!=expected_cabs)return -1;
 u32 addr_count=cab_count?cab_count:cib_count;
 if(!addr_off||addr_off&7||!arange(addr_off,(u64)addr_count*8,sm_bytes))return -1;
 u64 old_cib_paddr=0,old_cab_paddr=0;const u8*cabp=NULL;u32 cab_index=0,cib_local=cib_index;
 if(cab_count){
  if(!old_cab||!new_cab||!new_cab_paddr||new_cab_paddr==new_cib_paddr||!physical_range_a(a,new_cab_paddr,1))return -1;
  cab_index=cib_index/cibs_per_cab;cib_local=cib_index%cibs_per_cab;
  old_cab_paddr=al8(spaceman+addr_off+(u64)cab_index*8);
  if(!old_cab_paddr||old_cab_paddr==new_cab_paddr||!physical_range_a(a,old_cab_paddr,1)||checksum_a(old_cab,a->block)||
     al8(old_cab+8)!=old_cab_paddr||al8(old_cab+16)>xid||al4(old_cab+24)!=(APFS_OBJECT_EPHEMERAL|6)||al4(old_cab+28)||
     al4(old_cab+32)!=cab_index)return -1;
  u32 cab_records=al4(old_cab+36);u32 expected_cab_records=MIN(cibs_per_cab,cib_count-(u64)cab_index*cibs_per_cab);
  if(!cab_records||cab_records!=expected_cab_records||cab_records>(a->block-CAB_HEAD)/8)return -1;
  cabp=old_cab+CAB_HEAD+(u64)cib_local*8;old_cib_paddr=al8(cabp);
  if(new_cab_paddr==new_bitmap_paddr||new_cab_paddr==old_cib_paddr||new_cab_paddr==old_cab_paddr)return -1;
 }else{
  if(old_cab||new_cab_paddr)return -1;
  old_cib_paddr=al8(spaceman+addr_off+(u64)cib_index*8);
 }
 if(new_cib_paddr==old_cab_paddr||new_bitmap_paddr==old_cib_paddr||new_bitmap_paddr==old_cab_paddr)return -1;
 u64 cib_base=(u64)cib_index*chunks_per_cib;u32 expected_chunks=(u32)MIN(chunks_per_cib,dev_chunks-cib_base);
 if(!old_cib_paddr||old_cib_paddr==new_cib_paddr||!physical_range_a(a,old_cib_paddr,1)||checksum_a(old_cib,a->block)||
    al8(old_cib+8)!=old_cib_paddr||al8(old_cib+16)>xid||(al4(old_cib+24)&~APFS_OBJECT_STORAGE_MASK)!=7||!(al4(old_cib+24)&APFS_OBJECT_STORAGE_MASK)||al4(old_cib+28)||
    al4(old_cib+32)!=cib_index||al4(old_cib+36)!=expected_chunks||expected_chunks>(a->block-CIB_HEAD)/CI_SIZE)return -1;
 u64 cib_xid=al8(old_cib+16),max_ci_xid=0;u32 selected_off=0;u64 selected_addr=0;u32 selected_blocks=0,selected_free=0;u64 selected_bitmap=0;
 for(u32 j=0;j<expected_chunks;j++){
  const u8*ci=old_cib+CIB_HEAD+(u64)j*CI_SIZE;u64 global=cib_base+j;
  if(global>=dev_chunks||global>~(u64)0/bpc)return -1;u64 expected_addr=global*bpc;
  u32 blocks=(u32)MIN((u64)bpc,dev_blocks-expected_addr);u64 ci_xid=al8(ci);
  if(!ci_xid||ci_xid>cib_xid||al8(ci+8)!=expected_addr||al4(ci+16)!=blocks||al4(ci+20)>blocks)return -1;
  if(ci_xid>max_ci_xid)max_ci_xid=ci_xid;
  if(j==chunk_index){selected_off=CIB_HEAD+j*CI_SIZE;selected_addr=expected_addr;selected_blocks=blocks;selected_free=al4(ci+20);selected_bitmap=al8(ci+24);}
 }
 if(cib_xid!=max_ci_xid||!selected_blocks||selected_free<wanted||dev_free<wanted||wanted>selected_blocks)return -1;
 if(selected_bitmap&&(!old_bitmap||!physical_range_a(a,selected_bitmap,1)||selected_bitmap==new_bitmap_paddr||
    selected_bitmap==new_cib_paddr||selected_bitmap==new_cab_paddr))return -1;
 if(!selected_bitmap&&selected_free!=selected_blocks)return -1;
 u8*tmp=a->io->alloc(a->io->context,(size_t)a->block*4);if(!tmp)return -1;
 u8*smcopy=tmp,*cibcopy=tmp+a->block,*cabcopy=tmp+(size_t)a->block*2,*bitmapcopy=tmp+(size_t)a->block*3;
 if(selected_bitmap)memcpy(bitmapcopy,old_bitmap,a->block);else memset(bitmapcopy,0,a->block);
 u32 actual_free=0;for(u32 i=0;i<selected_blocks;i++)if(!(bitmapcopy[i>>3]&(1u<<(i&7))))actual_free++;
 if(actual_free!=selected_free){a->io->free(a->io->context,tmp);return -1;}
 u32 bit=0;int found_run=0;
 for(;bit<=selected_blocks-wanted;bit++){
  unsigned j=0;while(j<wanted&&!(bitmapcopy[(bit+j)>>3]&(1u<<((bit+j)&7))))j++;
  if(j==wanted){found_run=1;break;}
 }
 if(!found_run){a->io->free(a->io->context,tmp);return -1;}u64 allocated=selected_addr+bit;
 if(!physical_range_a(a,allocated,wanted)){a->io->free(a->io->context,tmp);return -1;}
 for(unsigned j=0;j<wanted;j++){
  u64 p=allocated+j;if(p==new_cib_paddr||p==new_bitmap_paddr||p==new_cab_paddr||p==old_cib_paddr||p==old_cab_paddr||p==selected_bitmap){
   a->io->free(a->io->context,tmp);return -1;
  }
  bitmapcopy[(bit+j)>>3]|=(u8)(1u<<((bit+j)&7));
 }

 memcpy(smcopy,spaceman,sm_bytes);memcpy(cibcopy,old_cib,a->block);if(cab_count)memcpy(cabcopy,old_cab,a->block);
 aw64(cibcopy+8,new_cib_paddr);aw64(cibcopy+16,xid);aw64(cibcopy+selected_off,xid);
 aw32(cibcopy+selected_off+20,selected_free-wanted);aw64(cibcopy+selected_off+24,new_bitmap_paddr);checksum_set_a(cibcopy,a->block);
 if(cab_count){aw64(cabcopy+8,new_cab_paddr);aw64(cabcopy+16,xid);aw64(cabcopy+CAB_HEAD+(u64)cib_local*8,new_cib_paddr);checksum_set_a(cabcopy,a->block);
  aw64(smcopy+addr_off+(u64)cab_index*8,new_cab_paddr);
 }else aw64(smcopy+addr_off+(u64)cib_index*8,new_cib_paddr);
 aw64(smcopy+SM_FREE_COUNT,dev_free-wanted);aw64(smcopy+16,xid);checksum_set_a(smcopy,sm_bytes);
 if(checksum_a(smcopy,sm_bytes)||checksum_a(cibcopy,a->block)||(cab_count&&checksum_a(cabcopy,a->block))){a->io->free(a->io->context,tmp);return -1;}
 memcpy(new_sm,smcopy,sm_bytes);memcpy(new_cib,cibcopy,a->block);if(cab_count)memcpy(new_cab,cabcopy,a->block);memcpy(new_bitmap,bitmapcopy,a->block);
 for(unsigned j=0;j<wanted;j++)allocated_blocks[j]=allocated+j;
 *out=(ApfsChunkAllocation){.block=allocated,.cib_paddr=new_cib_paddr,.cab_paddr=new_cab_paddr,.bitmap_paddr=new_bitmap_paddr,
  .cib_index=cib_index,.chunk_index=chunk_index,.used_cab=!!cab_count,.allocated_count=wanted};
 a->io->free(a->io->context,tmp);return 0;
}
static int spaceman_chunk_alloc_cow_a(Apfs*a,const u8*spaceman,size_t sm_bytes,unsigned cib_index,unsigned chunk_index,
 const u8*old_cib,const u8*old_cab,const u8*old_bitmap,u64 new_cib_paddr,u64 new_cab_paddr,u64 new_bitmap_paddr,u64 xid,
 u8*new_sm,u8*new_cib,u8*new_cab,u8*new_bitmap,ApfsChunkAllocation*out){
 u64 block;return spaceman_chunk_alloc_run_cow_a(a,spaceman,sm_bytes,cib_index,chunk_index,old_cib,old_cab,old_bitmap,
   1,&block,new_cib_paddr,new_cab_paddr,new_bitmap_paddr,xid,new_sm,new_cib,new_cab,new_bitmap,out);
}
/* Restate the internal-pool allocation bitmap staged by this transaction as a
 * census of the pool objects the new checkpoint keeps: the chunk's CIB, its CAB
 * and the chunk bitmap. Every other pool block goes back to free, because a
 * superseded copy that keeps its bit would read as an allocation no reachable
 * object owns. Returns 0 when there is nothing staged to fix up. */
static int ip_bitmap_restate_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,u64 ip_page_paddr,
 u64 new_cib_paddr,u64 new_cab_paddr,u64 new_bitmap_paddr){
 if(!t||!t->a||!t->entry||!old_sm||sm_bytes!=t->a->block||!ip_page_paddr)return -1;
 const u64 ip_base=al8(old_sm+176),ip_count=al8(old_sm+152),bits=(u64)t->a->block*8;
 if(!ip_count||!bits)return 0;
 unsigned slot=~0u;
 for(unsigned e=0;e<t->count;e++)
  if(t->entry[e].block==ip_page_paddr&&t->entry[e].phase<APFS_TX_PUBLISH){slot=e;break;}
 if(slot==~0u)return 0;
 /* The ring sits outside the pool it describes. A Superblock whose bitmap block
  * falls inside its own pool is describing itself, and the page there is the
  * caller's own copy rather than a census of anything. */
 if(ip_page_paddr>=ip_base&&ip_page_paddr-ip_base<ip_count)return 0;
 /* The page is a census, not a delta. A checker rebuilds it by walking the
  * pool, and a chunk contributes exactly three blocks: its Chunk Info Block,
  * the bitmap that CIB names, and its Chunk Address Block when it uses one.
  * Anything else -- including what the allocator left in this page before the
  * COW moved the chunk -- names a block nothing owns. */
 const u64 live[3]={new_cib_paddr,new_bitmap_paddr,new_cab_paddr};
 unsigned inpool=0;
 for(unsigned k=0;k<3;k++){
  const u64 b=live[k];
  if(b&&b>=ip_base&&b-ip_base<ip_count)inpool=1;}
 if(!inpool)return 0;
 u8*page=t->a->io->alloc(t->a->io->context,t->a->block);if(!page)return -1;
 memset(page,0,t->a->block);
 for(unsigned k=0;k<3;k++){
  const u64 b=live[k];
  if(!b||b<ip_base||b-ip_base>=ip_count)continue;
  u64 l=(b-ip_base)%bits;page[l>>3]|=(u8)(1u<<(l&7));
 }
 /* The IP bitmap page is raw allocation data, not an object: it carries no
  * Fletcher checksum header, so nothing is folded into its first bytes. */
 memcpy(t->entry[slot].data,page,t->a->block);
 t->a->io->free(t->a->io->context,page);return 0;
}
static int tx_stage_spaceman_chunk_alloc_run_a(ApfsTx*t,const u8*spaceman,size_t sm_bytes,
 unsigned cib_index,unsigned chunk_index,const u8*old_cib,const u8*old_cab,const u8*old_bitmap,
 unsigned wanted,u64*allocated_blocks,u64 new_cib_paddr,u64 new_cab_paddr,u64 new_bitmap_paddr,
 u64 new_sm_paddr,u64 xid,ApfsChunkAllocation*out){
 if(!t||!t->a||!t->entry||t->attempted||!spaceman||!new_sm_paddr||!allocated_blocks||!wanted||wanted>SIZE_MAX/sizeof(u64)||
    !physical_range_a(t->a,new_sm_paddr,1)||t->count>t->capacity)return -1;
 size_t bytes=(size_t)t->count*t->a->block;u8*backup=bytes?t->a->io->alloc(t->a->io->context,bytes):NULL;
 if(bytes&&!backup)return -1;unsigned initial=t->count,reserved_initial=t->reserved_count;for(unsigned j=0;j<initial;j++)memcpy(backup+(size_t)j*t->a->block,t->entry[j].data,t->a->block);
 u64*run=t->a->io->alloc(t->a->io->context,(size_t)wanted*sizeof *run);if(!run){if(backup)t->a->io->free(t->a->io->context,backup);return -1;}
 u8*sm=t->a->io->alloc(t->a->io->context,t->a->block),*cib=t->a->io->alloc(t->a->io->context,t->a->block),
   *cab=t->a->io->alloc(t->a->io->context,t->a->block),*bitmap=t->a->io->alloc(t->a->io->context,t->a->block);
 if(!sm||!cib||!cab||!bitmap){if(sm)t->a->io->free(t->a->io->context,sm);if(cib)t->a->io->free(t->a->io->context,cib);if(cab)t->a->io->free(t->a->io->context,cab);if(bitmap)t->a->io->free(t->a->io->context,bitmap);t->a->io->free(t->a->io->context,run);if(backup)t->a->io->free(t->a->io->context,backup);return -1;}
 ApfsChunkAllocation alloc;int rc=-1;
 if(spaceman_chunk_alloc_run_cow_a(t->a,spaceman,sm_bytes,cib_index,chunk_index,old_cib,old_cab,old_bitmap,
      wanted,run,new_cib_paddr,new_cab_paddr,new_bitmap_paddr,xid,sm,cib,cab,bitmap,&alloc))goto done;
 if(new_sm_paddr==new_cib_paddr||new_sm_paddr==new_cab_paddr||new_sm_paddr==new_bitmap_paddr||
    (new_sm_paddr==al8(spaceman+8)&&al8(spaceman+16)!=xid)||new_sm_paddr==al8(old_cib+8)||
    (old_cab&&new_sm_paddr==al8(old_cab+8))||chunk_index>=al4(old_cib+36)||
    new_sm_paddr==al8(old_cib+40+(u64)chunk_index*32+24))goto done;
 for(unsigned j=0;j<wanted;j++)if(run[j]==new_sm_paddr)goto done;
 if(tx_reserve_exact_a(t,new_bitmap_paddr)||tx_reserve_exact_a(t,new_cib_paddr)||
    (alloc.used_cab&&tx_reserve_exact_a(t,new_cab_paddr))||tx_reserve_exact_a(t,new_sm_paddr))goto done;
 for(unsigned j=0;j<wanted;j++)if(tx_reserve_exact_a(t,run[j]))goto done;
 if(tx_stage_a(t,APFS_TX_METADATA,new_bitmap_paddr,bitmap)||tx_stage_a(t,APFS_TX_METADATA,new_cib_paddr,cib)||
    (alloc.used_cab&&tx_stage_a(t,APFS_TX_METADATA,new_cab_paddr,cab))||
    tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,new_sm_paddr,sm))goto done;
 /* The IP bitmap pages staged before this point still describe the pool as it
  * was. Now that the chunk's CIB, CAB and bitmap are known, restate them as the
  * census of what the next checkpoint keeps. */
 /* The page the Spaceman COW published is named by the new Superblock's own
  * bitmap index array: read it from the copy this transaction stages. */
 {u64 ip_page=0;
  for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==new_sm_paddr&&t->entry[e].phase==APFS_TX_CHECKPOINT_DATA){
   const u8*nsm=t->entry[e].data;
   /* sm_ip_bitmap_offset names the array of bitmap-block indices; the first
    * entry selects the copy the ring at sm_ip_bm_base keeps live for this
    * checkpoint. */
   const u32 boff=al4(nsm+328);
   /* Without a bitmap-list offset there is no live copy to name, and a
    * synthetic Superblock in a test leaves it zero. */
   if(boff&&(u64)boff+2<=sm_bytes)ip_page=al8(nsm+168)+al2(nsm+boff);break;}
  /* Only restate a page this transaction actually writes: a caller that stages
   * a synthetic Superblock without an IP bitmap array has nothing to restate. */
  if(ip_page&&physical_range_a(t->a,ip_page,1)&&
     ip_bitmap_restate_a(t,spaceman,sm_bytes,ip_page,
        new_cib_paddr,alloc.used_cab?new_cab_paddr:0,new_bitmap_paddr))goto done;}
 /* The chunk's own bitmap has the same problem one level down: the COW copies
  * it from the old block and marks the file data run, but every metadata block
  * this transaction writes into the chunk belongs there too, and every block
  * whose old copy it supersedes does not. Restate it now that the whole
  * transaction is staged, and keep the CIB's free count in step. */
 {const u64 base=40+(u64)chunk_index*32;
  const u64 chunk_addr=al8(old_cib+base+8);
  const u32 chunk_blocks=al4(old_cib+base+16);
  u64 superseded[4];unsigned ns=0;
  if(al8(old_cib+8))superseded[ns++]=al8(old_cib+8);
  if(alloc.used_cab&&al8(old_cab+8))superseded[ns++]=al8(old_cab+8);
  if(al8(old_cib+base+24))superseded[ns++]=al8(old_cib+base+24);
  u32 freed=0;
  /* A chunk the CIB gives no base address for is one this transaction does not
   * own: leave its bitmap exactly as the COW wrote it. */
  if(chunk_addr&&chunk_blocks){
   if(chunk_bitmap_restate_a(t,new_bitmap_paddr,old_bitmap,chunk_addr,chunk_blocks,superseded,ns,&freed))goto done;
   for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==new_cib_paddr&&t->entry[e].phase==APFS_TX_METADATA){
    aw32(t->entry[e].data+base+20,freed);checksum_set_a(t->entry[e].data,t->a->block);break;}
   /* The device-wide free count is the sum of the chunks' free counts, so it
    * moves with the bitmap: recompute it from the CIB. Only a restate that
    * actually cleared or set bits moves it; a caller staging synthetic blocks
    * keeps the count the COW applied. */
   if(freed)for(unsigned e=0;e<t->count;e++)if(t->entry[e].block==new_cib_paddr&&t->entry[e].phase==APFS_TX_METADATA){
    const u32 nchunks=al4(t->entry[e].data+36);u64 sum=0;
    for(u32 c=0;c<nchunks;c++)sum+=al4(t->entry[e].data+40+(u64)c*32+20);
    for(unsigned f=0;f<t->count;f++)if(t->entry[f].block==new_sm_paddr&&t->entry[f].phase==APFS_TX_CHECKPOINT_DATA){
     aw64(t->entry[f].data+72,sum);checksum_set_a(t->entry[f].data,t->a->block);break;}
    break;}
  }}
 memcpy(allocated_blocks,run,(size_t)wanted*sizeof *run);*out=alloc;rc=0;
done:if(rc){for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
  t->count=initial;t->reserved_count=reserved_initial;for(unsigned j=0;j<initial;j++)memcpy(t->entry[j].data,backup+(size_t)j*t->a->block,t->a->block);}
 t->a->io->free(t->a->io->context,sm);t->a->io->free(t->a->io->context,cib);t->a->io->free(t->a->io->context,cab);t->a->io->free(t->a->io->context,bitmap);t->a->io->free(t->a->io->context,run);if(backup)t->a->io->free(t->a->io->context,backup);return rc;
}
static int tx_stage_spaceman_chunk_alloc_a(ApfsTx*t,const u8*spaceman,size_t sm_bytes,
 unsigned cib_index,unsigned chunk_index,const u8*old_cib,const u8*old_cab,const u8*old_bitmap,
 u64 new_cib_paddr,u64 new_cab_paddr,u64 new_bitmap_paddr,u64 new_sm_paddr,u64 xid,ApfsChunkAllocation*out){
 u64 block;return tx_stage_spaceman_chunk_alloc_run_a(t,spaceman,sm_bytes,cib_index,chunk_index,old_cib,old_cab,old_bitmap,
  1,&block,new_cib_paddr,new_cab_paddr,new_bitmap_paddr,new_sm_paddr,xid,out);
}
static int tx_stage_ip_chunk_alloc_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_ip_bitmaps,size_t ip_bitmaps_bytes,unsigned ip_bitmap_index,
 const u64*reserved,unsigned reserved_count,u64 new_sm_paddr,
 unsigned cib_index,unsigned chunk_index,const u8*old_cib,const u8*old_cab,const u8*old_chunk_bitmap,
 u64 new_cib_paddr,u64 new_cab_paddr,u64 new_chunk_bitmap_paddr,u64 xid,
 ApfsIpAllocation*ip_out,ApfsChunkAllocation*chunk_out){
 if(!t||!t->a||!t->entry||t->attempted||!old_sm||!ip_out||!chunk_out||!reserved_count||t->count>t->capacity||
    (new_sm_paddr&&new_sm_paddr==al8(old_sm+8)))return -1;
 size_t bytes;if(t->count&&t->a->block>SIZE_MAX/t->count)return -1;bytes=(size_t)t->count*t->a->block;
 u8*backup=bytes?t->a->io->alloc(t->a->io->context,bytes):NULL;if(bytes&&!backup)return -1;
 unsigned initial=t->count;for(unsigned i=0;i<initial;i++)memcpy(backup+(size_t)i*t->a->block,t->entry[i].data,t->a->block);
 ApfsIpAllocation ip;u8*sm=NULL;int rc=-1;
 /* Copy-on-writing a chunk replaces its bitmap and possibly its CIB, so the
  * blocks holding the old copies leave the pool in the same step. Their bits
  * must be cleared, or the pool bitmap will claim blocks that no reachable pool
  * object occupies -- exactly the mismatch apfsck reports. */
 if(tx_stage_spaceman_ip_alloc_a(t,old_sm,sm_bytes,old_ip_bitmaps,ip_bitmaps_bytes,ip_bitmap_index,xid,reserved,reserved_count,new_sm_paddr,&ip))goto rollback;
 for(unsigned i=0;i<t->count;i++)if(t->entry[i].block==new_sm_paddr&&t->entry[i].phase==APFS_TX_CHECKPOINT_DATA){sm=t->entry[i].data;break;}
 if(!sm||tx_stage_spaceman_chunk_alloc_a(t,sm,sm_bytes,cib_index,chunk_index,old_cib,old_cab,old_chunk_bitmap,
     new_cib_paddr,new_cab_paddr,new_chunk_bitmap_paddr,new_sm_paddr,xid,chunk_out))goto rollback;
  *ip_out=ip;rc=0;goto done;
rollback:for(unsigned i=initial;i<t->count;i++)if(t->entry[i].data)t->a->io->free(t->a->io->context,t->entry[i].data);
 t->count=initial;for(unsigned i=0;i<initial;i++)memcpy(t->entry[i].data,backup+(size_t)i*t->a->block,t->a->block);
done:if(backup)t->a->io->free(t->a->io->context,backup);return rc;
}
/* Compose IP-pool COW with a contiguous main-device data run as one rollback
 * unit. `reserved` includes the caller-selected COW destinations and candidate
 * data blocks; the result is returned only when both bitmap levels are staged. */
static int tx_stage_ip_chunk_alloc_run_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_ip_bitmaps,size_t ip_bitmaps_bytes,unsigned ip_bitmap_index,
 const u64*reserved,unsigned reserved_count,u64 new_sm_paddr,
 unsigned cib_index,unsigned chunk_index,const u8*old_cib,const u8*old_cab,const u8*old_chunk_bitmap,
 unsigned wanted,u64*allocated_blocks,u64 new_cib_paddr,u64 new_cab_paddr,u64 new_chunk_bitmap_paddr,u64 xid,
 ApfsIpAllocation*ip_out,ApfsChunkAllocation*chunk_out){
 if(!t||!t->a||!t->entry||t->attempted||!old_sm||!ip_out||!chunk_out||!reserved||!reserved_count||!wanted||
    !allocated_blocks||wanted>SIZE_MAX/sizeof(u64)||t->count>t->capacity||(new_sm_paddr&&new_sm_paddr==al8(old_sm+8)))return -1;
 if(t->count&&t->a->block>SIZE_MAX/t->count)return -1;size_t bytes=(size_t)t->count*t->a->block;
 u8*backup=bytes?t->a->io->alloc(t->a->io->context,bytes):NULL;if(bytes&&!backup)return -1;
 unsigned initial=t->count,reserved_initial=t->reserved_count;for(unsigned j=0;j<initial;j++)memcpy(backup+(size_t)j*t->a->block,t->entry[j].data,t->a->block);
 ApfsIpAllocation ip;ApfsChunkAllocation chunk;u64*run=t->a->io->alloc(t->a->io->context,(size_t)wanted*sizeof *run);u8*sm=NULL;int rc=-1;
 if(!run)goto rollback;
 if(tx_stage_spaceman_ip_alloc_a(t,old_sm,sm_bytes,old_ip_bitmaps,ip_bitmaps_bytes,ip_bitmap_index,xid,reserved,reserved_count,new_sm_paddr,&ip))goto rollback;
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==new_sm_paddr&&t->entry[j].phase==APFS_TX_CHECKPOINT_DATA){sm=t->entry[j].data;break;}
 if(!sm||tx_stage_spaceman_chunk_alloc_run_a(t,sm,sm_bytes,cib_index,chunk_index,old_cib,old_cab,old_chunk_bitmap,
      wanted,run,new_cib_paddr,new_cab_paddr,new_chunk_bitmap_paddr,new_sm_paddr,xid,&chunk))goto rollback;
 memcpy(allocated_blocks,run,(size_t)wanted*sizeof *run);*ip_out=ip;*chunk_out=chunk;rc=0;goto done;
rollback:for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved_initial;for(unsigned j=0;j<initial;j++)memcpy(t->entry[j].data,backup+(size_t)j*t->a->block,t->a->block);
done:if(run)t->a->io->free(t->a->io->context,run);if(backup)t->a->io->free(t->a->io->context,backup);return rc;
}
/* Locate a contiguous free run by scanning every main-device chunk recorded
 * by Spaceman. The chosen CIB/CAB/bitmap are returned in caller-owned buffers;
 * callers no longer have to guess or provide a chunk index. */
static int spaceman_chunk_find_run_a(Apfs*a,const u8*sm,size_t sm_bytes,u64 xid,unsigned wanted,
 unsigned*cib_out,unsigned*chunk_out,u64*run_start_out,u8*old_cib,u8*old_cab,u8*old_bitmap){

 enum {SM_DEV=48,SM_ADDR_OFFSET=80,SM_BLOCKS_PER_CHUNK=36,SM_CHUNKS_PER_CIB=40,SM_CIBS_PER_CAB=44,
       SM_STRUCT_SIZE=340,SM_DATAZONE_END=2496,CIB_HEAD=40,CAB_HEAD=40,CI_SIZE=32};
 if(!a||!a->io||!a->io->alloc||!a->io->free||!sm||sm_bytes!=a->block||!wanted||!cib_out||!chunk_out||!run_start_out||!old_cib||!old_bitmap||
    checksum_a(sm,sm_bytes)||al4(sm+24)!=(APFS_OBJECT_EPHEMERAL|5)||al4(sm+32)!=a->block||
    al4(sm+SM_STRUCT_SIZE)>sm_bytes||!xid||xid<al8(sm+16))return -1;
 u32 bpc=al4(sm+SM_BLOCKS_PER_CHUNK),cpc=al4(sm+SM_CHUNKS_PER_CIB),cibs_per_cab=al4(sm+SM_CIBS_PER_CAB);
 u64 dev_blocks=al8(sm+SM_DEV),dev_chunks=al8(sm+SM_DEV+8),dev_free=al8(sm+72);u32 cib_count=al4(sm+SM_DEV+16),cab_count=al4(sm+SM_DEV+20),addr_off=al4(sm+SM_ADDR_OFFSET);
 if(!bpc||bpc!=(u64)a->block*8||!cpc||cpc!=(a->block-CIB_HEAD)/CI_SIZE||!cibs_per_cab||
    cibs_per_cab!=(a->block-CAB_HEAD)/8||!dev_blocks||dev_blocks>a->blocks||
    dev_chunks!=dev_blocks/bpc+(dev_blocks%bpc!=0)||!cib_count||cib_count!=dev_chunks/cpc+(dev_chunks%cpc!=0)||!dev_free)return -1;
 u64 want_cabs=cib_count/cibs_per_cab+(cib_count%cibs_per_cab!=0);if(want_cabs==1)want_cabs=0;if(cab_count!=want_cabs)return -1;
 u32 addr_count=cab_count?cab_count:cib_count;
 if(!addr_off||(addr_off&7)||!arange(addr_off,(u64)addr_count*8,sm_bytes))return -1;
 u8*cabtmp=cab_count?old_cab:a->io->alloc(a->io->context,a->block);if(!cabtmp)return -1;
 int result=-1;
 for(u32 ci=0;ci<cib_count;ci++){
  u64 cib_paddr=0;u32 cab_index=0,cib_local=ci%cibs_per_cab;
  if(cab_count){cab_index=ci/cibs_per_cab;u64 cab_paddr=al8(sm+addr_off+(u64)cab_index*8);
   if(!cab_paddr||!physical_range_a(a,cab_paddr,1)||abytes(a,cab_paddr*(u64)a->block,cabtmp,a->block)||checksum_a(cabtmp,a->block)||
      al8(cabtmp+8)!=cab_paddr||al8(cabtmp+16)>xid||(al4(cabtmp+24)&~APFS_OBJECT_STORAGE_MASK)!=6||!(al4(cabtmp+24)&APFS_OBJECT_STORAGE_MASK)||al4(cabtmp+28)||al4(cabtmp+32)!=cab_index)goto done;
   u32 records=al4(cabtmp+36),expected=MIN(cibs_per_cab,cib_count-(u64)cab_index*cibs_per_cab);
   if(records!=expected||!records||records>(a->block-CAB_HEAD)/8)goto done;
   cib_paddr=al8(cabtmp+CAB_HEAD+(u64)cib_local*8);
  }else cib_paddr=al8(sm+addr_off+(u64)ci*8);
  u64 global_base=(u64)ci*cpc;u32 chunks=(u32)MIN(cpc,dev_chunks-global_base);
  if(!cib_paddr||!physical_range_a(a,cib_paddr,1)||abytes(a,cib_paddr*(u64)a->block,old_cib,a->block)||checksum_a(old_cib,a->block)||
     al8(old_cib+8)!=cib_paddr||al8(old_cib+16)>xid||(al4(old_cib+24)&~APFS_OBJECT_STORAGE_MASK)!=7||!(al4(old_cib+24)&APFS_OBJECT_STORAGE_MASK)||al4(old_cib+28)||
     al4(old_cib+32)!=ci||al4(old_cib+36)!=chunks||chunks>(a->block-CIB_HEAD)/CI_SIZE)goto done;
  u64 maxxid=0;
  for(u32 j=0;j<chunks;j++){
   const u8*e=old_cib+CIB_HEAD+(u64)j*CI_SIZE;u64 global=global_base+j,expected=global*bpc;u32 blocks=(u32)MIN((u64)bpc,dev_blocks-expected);
   u64 exid=al8(e);if(!exid||exid>al8(old_cib+16)||al8(e+8)!=expected||al4(e+16)!=blocks||al4(e+20)>blocks)goto done;
   if(exid>maxxid)maxxid=exid;
  }
  if(al8(old_cib+16)!=maxxid)goto done;
  for(u32 j=0;j<chunks;j++){
   const u8*e=old_cib+CIB_HEAD+(u64)j*CI_SIZE;u32 blocks=al4(e+16),free_count=al4(e+20);u64 bitmap=al8(e+24);
   if(free_count<wanted||blocks<wanted)continue;
   if(bitmap){if(!physical_range_a(a,bitmap,1)||bitmap==cib_paddr||(cab_count&&bitmap==al8(cabtmp+8))||abytes(a,bitmap*(u64)a->block,old_bitmap,a->block))goto done;}
   else{if(free_count!=blocks)goto done;memset(old_bitmap,0,a->block);}
   u32 actual=0;for(u32 k=0;k<blocks;k++)if(!(old_bitmap[k>>3]&(1u<<(k&7))))actual++;
   if(actual!=free_count)goto done;
   for(u32 start=0;start<=blocks-wanted;start++){
    unsigned k=0;while(k<wanted&&!(old_bitmap[(start+k)>>3]&(1u<<((start+k)&7))))k++;
    if(k==wanted){*cib_out=ci;*chunk_out=j;*run_start_out=al8(e+8)+start;result=0;goto done;}
    start+=k;
   }
  }
 }
done:if(!cab_count)a->io->free(a->io->context,cabtmp);return result;
}
/* Fully automatic main-data allocation: scan all chunks, reserve the chosen
 * data run, reserve replacement Spaceman/CIB/CAB/bitmap blocks from the full
 * IP pool, select an IP bitmap segment with remaining capacity, then stage both
 * COW levels as one rollback unit. No chunk or replacement block is caller-picked. */
static int tx_stage_ip_chunk_alloc_run_volume_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_ip_bitmaps,size_t ip_bitmaps_bytes,unsigned wanted,u64 xid,
 u64*allocated_blocks,ApfsIpAllocation*ip_out,ApfsChunkAllocation*chunk_out);
/* Coordinator that keeps the replacement Spaceman in a caller-chosen block. The
 * checkpoint data ring owns it, so the caller — not the pool allocator — decides
 * where it goes; the pool only yields CIB/CAB/bitmap copies. */
#define DBG(x) do{}while(0)
static int tx_stage_ip_chunk_alloc_run_volume_at_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_ip_bitmaps,size_t ip_bitmaps_bytes,unsigned wanted,u64 xid,
 u64*allocated_blocks,u64 new_sm_paddr,
 ApfsIpAllocation*ip_out,ApfsChunkAllocation*chunk_out){
 if(!t||!t->a||!old_sm||!old_ip_bitmaps||!wanted||!allocated_blocks||!ip_out||!chunk_out||t->attempted)return -1;
 memset(ip_out,0,sizeof *ip_out);memset(chunk_out,0,sizeof *chunk_out);
 unsigned initial=t->count,reserved_initial=t->reserved_count;u8*cib=t->a->io->alloc(t->a->io->context,t->a->block);
 u8*bitmap=t->a->io->alloc(t->a->io->context,t->a->block);u8*cab=NULL;u64*chosen=NULL,*reserved=NULL;
 const u8*ip_bitmaps=old_ip_bitmaps;u8*cleaned=NULL;int rc=-1;
 if(!cib||!bitmap)goto done;u32 cab_count=al4(old_sm+48+20);if(cab_count){cab=t->a->io->alloc(t->a->io->context,t->a->block);if(!cab)goto done;}
 unsigned ci=0,chunk=0;u64 run_start=0;
 if(spaceman_chunk_find_run_a(t->a,old_sm,sm_bytes,xid,wanted,&ci,&chunk,&run_start,cib,cab,bitmap))goto done;
 for(unsigned j=0;j<wanted;j++)if(tx_reserve_exact_a(t,run_start+j))goto rollback;
 unsigned metadata_count=3+(cab_count?1:0);
 chosen=t->a->io->alloc(t->a->io->context,(size_t)metadata_count*sizeof(u64));
 if(!chosen)goto rollback;
 u32 nbitmaps=al4(old_sm+160);if(!nbitmaps||nbitmaps>0x7fffffffu||nbitmaps>SIZE_MAX/t->a->block||ip_bitmaps_bytes!=(size_t)nbitmaps*t->a->block)goto rollback;
 u64 ip_count=al8(old_sm+152),ip_base=al8(old_sm+176),bits=(u64)t->a->block*8;
 if(!ip_count||!bits||nbitmaps!=ip_count/bits+(ip_count%bits!=0))goto rollback;
 unsigned selected_bitmap=~0u;
 if(tx_reserve_ip_blocks_a(t,old_sm,sm_bytes,ip_bitmaps,ip_bitmaps_bytes,0,xid,metadata_count,chosen))goto rollback;
 for(unsigned idx=0;idx<nbitmaps&&selected_bitmap==~0u;idx++){
  u64 base=(u64)idx*bits,limit=MIN(bits,ip_count-base);
  for(u64 bit=0;bit<limit;bit++)if(!(ip_bitmaps[(size_t)idx*t->a->block+(bit>>3)]&(1u<<(bit&7)))){
   u64 block=ip_base+base+bit;int busy=0;for(unsigned k=0;k<t->reserved_count;k++)if(t->reserved[k]==block){busy=1;break;}
   for(unsigned k=0;k<t->count&&!busy;k++)if(t->entry[k].block==block)busy=1;if(!busy){selected_bitmap=idx;break;}
  }
 }
 if(selected_bitmap==~0u||t->reserved_count>t->reserved_capacity||t->reserved_count>SIZE_MAX/sizeof(u64))goto rollback;
 size_t reserved_bytes=(size_t)t->reserved_count*sizeof(u64);reserved=reserved_bytes?t->a->io->alloc(t->a->io->context,reserved_bytes):NULL;
 if(reserved_bytes&&!reserved)goto rollback;
 if(reserved_bytes)memcpy(reserved,t->reserved,reserved_bytes);
 {u64*run=t->a->io->alloc(t->a->io->context,(size_t)wanted*sizeof(u64));if(!run)goto rollback;
  /* The Spaceman sits in the checkpoint data ring when the caller names its
   * block; otherwise the pool slot chosen above holds it. */
  rc=tx_stage_ip_chunk_alloc_run_a(t,old_sm,sm_bytes,ip_bitmaps,ip_bitmaps_bytes,selected_bitmap,
     reserved,t->reserved_count,new_sm_paddr?new_sm_paddr:chosen[0],ci,chunk,cib,cab,al8(cib+40+(u64)chunk*32+24)?bitmap:NULL,
     wanted,run,chosen[1],cab_count?chosen[3]:0,chosen[2],xid,ip_out,chunk_out);
  if(!rc){if(run[0]!=run_start)rc=-1;else for(unsigned j=0;j<wanted;j++)allocated_blocks[j]=run[j];}
  t->a->io->free(t->a->io->context,run);
 }
 if(!rc)goto done;
rollback:for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved_initial;memset(ip_out,0,sizeof *ip_out);memset(chunk_out,0,sizeof *chunk_out);
done:if(cab)t->a->io->free(t->a->io->context,cab);if(bitmap)t->a->io->free(t->a->io->context,bitmap);if(cib)t->a->io->free(t->a->io->context,cib);
 if(chosen)t->a->io->free(t->a->io->context,chosen);if(reserved)t->a->io->free(t->a->io->context,reserved);
 if(cleaned)t->a->io->free(t->a->io->context,cleaned);return rc;
}
/* Default coordinator: the Spaceman copy takes the first IP-pool block the pool
 * allocator picked. Callers that keep ephemerals in the checkpoint data ring use
 * the _at_ form and choose the block themselves. */
static int tx_stage_ip_chunk_alloc_run_volume_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_ip_bitmaps,size_t ip_bitmaps_bytes,unsigned wanted,u64 xid,
 u64*allocated_blocks,ApfsIpAllocation*ip_out,ApfsChunkAllocation*chunk_out){
 if(!t||!t->a||!old_sm||!old_ip_bitmaps||!allocated_blocks)return -1;
 /* The pool allocator picks the replacement Spaceman together with the CIB, the
  * chunk bitmap and (when present) the CAB; the coordinator then stages them. */
 /* No block is named: the pool allocator picks the Spaceman as well. */
 return tx_stage_ip_chunk_alloc_run_volume_at_a(t,old_sm,sm_bytes,old_ip_bitmaps,ip_bitmaps_bytes,wanted,xid,
      allocated_blocks,0,ip_out,chunk_out);
}
/* Virtual object IDs.
 *
 * Every COW node a transaction writes needs an object ID that no other node in
 * the container has ever used. APFS keeps that space ahead of the tree in
 * nx_next_oid (NXSB + 0x58): the lowest ID not yet handed out. Each OMAP also
 * records om_snapshot_tree_oid (+0x30), an ID reserved for the snapshot tree
 * that does not exist yet, so the free position is
 *
 *     highest of (nx_next_oid, every OMAP's om_snapshot_tree_oid)
 *
 * Handing out an ID below that ceiling would make two different objects share
 * an identity, which apfsck does not catch because each commit is internally
 * consistent -- the collision only shows up when a reader follows one of them.
 * That is why this is a separate, tested step rather than a detail inside the
 * composer.
 *
 * The publisher already rebuilds nx_next_oid by copying the old superblock, so
 * this allocator must also write the new value back into the NXSB it publishes;
 * otherwise the next writer starts from the old ceiling and reissues the IDs
 * this transaction just used. */
#define APFS_OID_INVALID 0xFFFF0000FFFFull  /* as written by mkapfs and by Apple when no snapshot tree exists */

typedef struct {u64 next;unsigned oids;} OidCursor;

/* Seed from the live NXSB plus both object maps. */
static int oid_cursor_begin_a(Apfs*a,const u8*nx,const u8*comap,const u8*vomap,OidCursor*out){
    if(!a||!nx||!comap||!vomap||!out)return -1;
    if(checksum_a(nx,a->block)||memcmp(nx+32,"NXSB",4))return -1;
    u64 next=al8(nx+88);                       /* nx_next_oid */
    if(!next)return -1;
    /* om_snapshot_tree_oid holds a reserved ID when a snapshot tree exists and
     * the invalid marker 0xFFFF0000FFFF when none does -- the fixture and a
     * fresh mkapfs volume both carry the marker. Treating it as an ID would
     * hand out 281470681808903 as the next object id and waste the space. */
    u64 seeded[3]={next,al8(comap+0x30),al8(vomap+0x30)};
    for(unsigned j=0;j<3;j++)
        if(seeded[j]!=APFS_OID_INVALID&&seeded[j]>next&&seeded[j]<=APFS_ID_MASK)next=seeded[j];
    /* It must be a usable object ID and must not run into the mask. */
    if(!next||next>~(u64)0-4096||next>APFS_ID_MASK)return -1;
    out->next=next;out->oids=0;
    return 0;
}

/* Hand out `count` consecutive IDs. Consecutive is fine: the ceiling only grows,
 * and a run cannot wrap a hash table in this profile. */
static int oid_take_a(OidCursor*cur,unsigned count,u64*out){
    if(!cur||!out||!count)return -1;
    if(cur->next>APFS_ID_MASK-count)return -1;
    for(unsigned j=0;j<count;j++)out[j]=cur->next+j;
    cur->next+=count;cur->oids+=count;
    return 0;
}

/* Write the advanced ceiling into a copy of the NXSB before it is published.
 * Called on the page the publisher stages, not on the caller's buffer. */
static int oid_publish_into_a(Apfs*a,u8*growing_nx,u64 next){
    if(!a||!growing_nx||!next||next>APFS_ID_MASK)return -1;
    if(memcmp(growing_nx+32,"NXSB",4))return -1;
    if(next<al8(growing_nx+88))return -1;      /* never move the ceiling back */
    aw64(growing_nx+88,next);
    checksum_set_a(growing_nx,a->block);
    return checksum_a(growing_nx,a->block);
}

/* The publisher builds the NXSB itself, so the ceiling is advanced on the page
 * it staged for publication rather than on a buffer the caller owns. */
static int oid_apply_to_tx_a(ApfsTx*t,u64 next){
 if(!t||!t->a||!t->entry)return -1;
 /* Every superblock copy this transaction writes has to carry the new ceiling.
  * The checkpoint descriptor ring keeps a second copy of the same superblock
  * and apfsck reads *that* one, so updating only the primary publish page would
  * leave the ring copy advertising the old ceiling and every fresh object would
  * look unassigned. */
 int published=0;
 for(unsigned j=0;j<t->count;j++){
  ApfsTxEntry*e=&t->entry[j];
  if((e->phase==APFS_TX_PUBLISH||e->phase==APFS_TX_CHECKPOINT_MAP)&&e->data&&
     !memcmp(e->data+32,"NXSB",4)){
   if(oid_publish_into_a(t->a,e->data,next))return -1;
   published++;
  }
 }
 return published?0:-1;
}

static int checkpoint_ring_plan_a(u32 ring_blocks,u32 old_next,u32 used,
 u32 occupied,u32*start_out,u32*next_out){
 if(!ring_blocks||old_next>=ring_blocks||!used||used>ring_blocks||occupied>=ring_blocks||
    used>ring_blocks-occupied||!start_out||!next_out)return -1;
 *start_out=old_next;*next_out=(u32)(((u64)old_next+used)%ring_blocks);return 0;
}
static int checkpoint_plan_a(Apfs*a,u32 desc_blocks,u32 desc_next,u32 desc_old_len,
 u32 data_blocks,u32 data_next,u32 data_old_len,unsigned map_blocks,unsigned data_used,
 ApfsCheckpointPlan*out){
 if(!a||!out||!desc_blocks||!data_blocks||!map_blocks||!data_used||
    map_blocks>=desc_blocks||data_used>=data_blocks)return -1;
 ApfsCheckpointPlan p={0};if(checkpoint_ring_plan_a(desc_blocks,desc_next,map_blocks+1,desc_old_len,&p.desc_start,&p.desc_next)||
    checkpoint_ring_plan_a(data_blocks,data_next,data_used,data_old_len,&p.data_start,&p.data_next))return -1;
 p.desc_len=map_blocks+1;p.data_len=data_used;*out=p;return 0;
}
static int checkpoint_superblock_build_a(Apfs*a,const u8*old,u8*out,u64 xid,
 u64 omap_paddr,u64 spaceman_oid,const ApfsCheckpointPlan*p){
 if(!a||!old||!out||old==out||!p||!xid||!omap_paddr||!spaceman_oid||
    checksum_a(old,a->block)||(al4(old+24)&0xffffu)!=1||memcmp(old+32,"NXSB",4)||
    al4(old+36)!=a->block||al8(old+40)!=a->blocks||xid<=al8(old+16)||!physical_range_a(a,omap_paddr,1))return -1;
 u32 de=al4(old+104),da=al4(old+108),dc=de&0x7fffffffu,db=da&0x7fffffffu;
 u64 dbase=al8(old+112),data_base=al8(old+120);if((de|da)&0x80000000u||!dc||!db||!arange(dbase,dc,a->blocks)||!arange(data_base,db,a->blocks)||
    !p->desc_len||!p->data_len||p->desc_start>=dc||p->desc_next>=dc||p->data_start>=db||p->data_next>=db||
    p->desc_len>dc||p->data_len>db||p->desc_len<2||
    (u32)(((u64)p->desc_start+p->desc_len)%dc)!=p->desc_next||
    (u32)(((u64)p->data_start+p->data_len)%db)!=p->data_next)return -1;
 memcpy(out,old,a->block);aw64(out+16,xid);aw64(out+96,xid+1);aw32(out+128,p->desc_next);aw32(out+132,p->data_next);
 aw32(out+136,p->desc_start);aw32(out+140,p->desc_len);aw32(out+144,p->data_start);aw32(out+148,p->data_len);
 aw64(out+152,spaceman_oid);aw64(out+160,omap_paddr);checksum_set_a(out,a->block);return checksum_a(out,a->block);
}
static int tx_stage_checkpoint_superblocks_a(ApfsTx*t,const u8*oldnx,const ApfsCheckpointPlan*p,
 u64 desc_base,u32 desc_blocks,u64 xid,u64 omap_paddr,u64 spaceman_oid){
 if(!t||!t->a||!oldnx||!p||!desc_base||!desc_blocks||desc_base>~(u64)0-desc_blocks||
    p->desc_start>=desc_blocks||p->desc_len<2||p->desc_len>desc_blocks||
    (u32)(((u64)p->desc_start+p->desc_len)%desc_blocks)!=p->desc_next)return -1;
 u64 desc_paddr=desc_base+(((u64)p->desc_start+p->desc_len-1)%desc_blocks);
 if(!physical_range_a(t->a,desc_paddr,1))return -1;u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);if(!copy)return -1;
 unsigned reserved_before=t->reserved_count;int rc=-1;
 if(checkpoint_superblock_build_a(t->a,oldnx,copy,xid,omap_paddr,spaceman_oid,p)||tx_reserve_exact_a(t,desc_paddr))goto done;
 if(tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,desc_paddr,copy)||tx_stage_a(t,APFS_TX_PUBLISH,0,copy))goto done;rc=0;
done:if(rc)t->reserved_count=reserved_before;t->a->io->free(t->a->io->context,copy);return rc;
}
/* Assemble the narrow, metadata-only container update through OMAP, the new
 * checkpoint map chain and NXSB publication. File/catalog edits and allocation
 * are staged by their planners first; this helper never dispatches filesystem writes. */
static int tx_stage_omap_checkpoint_a(ApfsTx*t,const u8*oldnx,const u8*oldomap,
 u64 old_root_ref,const ApfsOmapInsert*inserts,unsigned insert_count,u64 version_xid,u64 new_omap_paddr,
 u8**node_out,u64*node_oids,u64*node_refs,u8*node_used,unsigned per_insert,
 u64*new_root,int*root_grew,const ApfsCheckpointPlan*plan,u64 desc_base,u32 desc_blocks,
 const ApfsCheckpointMapping*maps,unsigned map_count,u64 spaceman_oid){
 if(node_used&&per_insert&&insert_count&&insert_count<=SIZE_MAX/per_insert)memset(node_used,0,(size_t)per_insert*insert_count);if(new_root)*new_root=0;if(root_grew)*root_grew=0;
 if(!t||!t->a||!t->entry||t->attempted||!oldnx||!oldomap||!plan||!maps||!map_count||!inserts||!insert_count||
    !node_out||!node_oids||!node_refs||!node_used||!per_insert||insert_count>SIZE_MAX/per_insert||!new_root||!root_grew||!spaceman_oid||
    checksum_a(oldnx,t->a->block)||al8(oldnx+16)!=t->a->container_xid||
    al8(oldnx+160)!=al8(oldomap+8)||al8(oldnx+152)!=spaceman_oid||
    version_xid<=al8(oldnx+16)||version_xid<=t->a->xid)return -1;
 u32 de=al4(oldnx+104),da=al4(oldnx+108),dc=de&0x7fffffffu,db=da&0x7fffffffu;
 if((de|da)&0x80000000u||!dc||!db||desc_base!=al8(oldnx+112)||desc_blocks!=dc||
    plan->desc_start!=al4(oldnx+128)||plan->data_start!=al4(oldnx+132)||
    plan->data_len!=map_count||plan->desc_len<2||plan->desc_next>=dc||plan->data_next>=db){return -1;}
 unsigned map_blocks;if(checkpoint_map_blocks_a(t->a,map_count,&map_blocks)||plan->desc_len!=map_blocks+1)return -1;
 u64 data_base=al8(oldnx+120);if(!arange(desc_base,dc,t->a->blocks)||!arange(data_base,db,t->a->blocks))return -1;
 unsigned checkpoint_objects=0,spaceman_maps=0;
 for(unsigned m=0;m<insert_count;m++){
  if(!inserts[m].oid||inserts[m].oid>APFS_ID_MASK||!physical_range_a(t->a,inserts[m].target_block,1)){return -1;}
  for(unsigned n=0;n<m;n++)if(inserts[n].oid==inserts[m].oid||inserts[n].target_block==inserts[m].target_block){return -1;}
  int staged=0;for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==inserts[m].target_block){
   ApfsTxEntry*e=&t->entry[j];if(e->phase==APFS_TX_FILE_DATA||e->phase==APFS_TX_METADATA)staged=1;
   else if(e->phase==APFS_TX_CHECKPOINT_DATA&&checksum_a(e->data,t->a->block)==0&&
       al8(e->data+8)==inserts[m].oid&&al8(e->data+16)==version_xid&&
       al4(e->data+24)==(APFS_OBJECT_EPHEMERAL|13)&&!memcmp(e->data+32,"APSB",4)){
    unsigned matches=0;for(unsigned k=0;k<map_count;k++)if(maps[k].paddr==e->block&&maps[k].size==t->a->block&&
       maps[k].oid==inserts[m].oid&&(maps[k].type&0xffffu)==13u&&maps[k].fs_oid==0)matches++;
    staged=matches==1;
   }
  }
  if(!staged){
   {u64 tb=inserts[m].target_block;}
   for(unsigned q=0;q<t->count&&q<9;q++){u64 bb=t->entry[q].block;}
   return -1;}
 }
 for(unsigned i=0;i<t->count;i++){
  ApfsTxEntry*e=&t->entry[i];
  if(e->phase==APFS_TX_CHECKPOINT_MAP||e->phase==APFS_TX_PUBLISH)return -1;
  if(e->phase!=APFS_TX_CHECKPOINT_DATA)continue;
  if(checksum_a(e->data,t->a->block)||al8(e->data+16)!=version_xid||
     (al4(e->data+24)&0xc0000000u)!=APFS_OBJECT_EPHEMERAL||!al8(e->data+8))return -1;
  unsigned matches=0;for(unsigned j=0;j<map_count;j++)if(maps[j].paddr==e->block&&maps[j].size==t->a->block&&
    maps[j].oid==al8(e->data+8)&&maps[j].type==al4(e->data+24)&&maps[j].subtype==al4(e->data+28)&&
    maps[j].fs_oid==0)matches++;
  if(matches!=1)return -1;checkpoint_objects++;
 }
 /* A map that describes the volume superblock counts it separately: that object
  * is metadata the container OMAP publishes, not a checkpoint-data ephemeral, so
  * it never appears in the loop above. */
 {unsigned ring_expected=0;
  for(unsigned j=0;j<map_count;j++)if((maps[j].type&0xffffu)!=13u)ring_expected++;
  if(checkpoint_objects!=ring_expected)return -1;}
 for(unsigned j=0;j<map_count;j++){
  const ApfsCheckpointMapping*m=&maps[j];int in_ring=0;
  /* A checkpoint map lists ring objects. One exception is allowed: the volume
   * superblock, which is a virtual object the container OMAP publishes rather
   * than an ephemeral. Callers that keep it out of the ring pass the mapping it
   * would have had; it still has to name a block this transaction writes. */
  const int is_volume_sb=((m->type&0xffffu)==13u);
  if(m->size!=t->a->block||m->fs_oid||!physical_range_a(t->a,m->paddr,1)||
     (!is_volume_sb&&(m->type&0xc0000000u)!=APFS_OBJECT_EPHEMERAL))return -1;
  for(unsigned k=0;k<plan->data_len;k++)if(m->paddr==data_base+((u64)plan->data_start+k)%db)in_ring=1;
  if(!in_ring&&!is_volume_sb)return -1;
  if(m->oid==spaceman_oid&&m->type==(APFS_OBJECT_EPHEMERAL|5)&&m->subtype==0)spaceman_maps++;
 }
 if(spaceman_maps!=1)return -1;
 if(t->count&&t->a->block>SIZE_MAX/t->count)return -1;size_t saved_bytes=(size_t)t->count*t->a->block;
 u8*saved=saved_bytes?t->a->io->alloc(t->a->io->context,saved_bytes):NULL;if(saved_bytes&&!saved)return -1;
 unsigned saved_count=t->count,saved_reserved=t->reserved_count;for(unsigned i=0;i<saved_count;i++)memcpy(saved+(size_t)i*t->a->block,t->entry[i].data,t->a->block);
 u64 root=0;unsigned node_count=0;int grew=0,rc=-1;memset(node_used,0,(size_t)per_insert*insert_count);*new_root=0;*root_grew=0;
 {int rr=tx_stage_omap_mappings_batch_a(t,oldomap,new_omap_paddr,old_root_ref,version_xid,inserts,insert_count,
      node_out,node_oids,node_refs,node_used,per_insert,&node_count,&root);if(rr||!node_count){goto rollback;}}
 for(unsigned j=0;j<map_count;j++)if(tx_reserve_exact_a(t,maps[j].paddr))goto rollback;
 {int m1=tx_stage_checkpoint_maps_a(t,plan,desc_base,desc_blocks,version_xid,maps,map_count);
  int m2=m1?0:tx_stage_checkpoint_superblocks_a(t,oldnx,plan,desc_base,desc_blocks,version_xid,new_omap_paddr,spaceman_oid);
  if(m1||m2){goto rollback;}}
  /* The caller reports whether the tree gained a level; that is a property of
   * the two nodes it built, and a caller that cannot hand both of them over
   * simply leaves the flag alone. */
 {u8*oldroot=t->a->io->alloc(t->a->io->context,t->a->block);if(!oldroot)goto rollback;ANode before,after;int ok=0;ApfsTxEntry*rootentry=NULL;
   for(unsigned k=0;k<t->count;k++)if(t->entry[k].block==root&&t->entry[k].phase==APFS_TX_METADATA)rootentry=&t->entry[k];
   if(rootentry&&!omap_read_ref_a(t->a,old_root_ref,oldroot)&&!node_fields_a(t->a,oldroot,&before,16,16,1,-1,7)&&
      !node_fields_a(t->a,rootentry->data,&after,16,16,1,-1,7)){grew=after.level>before.level;ok=1;}
   t->a->io->free(t->a->io->context,oldroot);if(!ok)grew=0;
  }
 *new_root=root;*root_grew=grew;rc=0;goto done;
rollback:for(unsigned i=saved_count;i<t->count;i++)if(t->entry[i].data)t->a->io->free(t->a->io->context,t->entry[i].data);
 t->count=saved_count;t->reserved_count=saved_reserved;for(unsigned i=0;i<saved_count;i++)memcpy(t->entry[i].data,saved+(size_t)i*t->a->block,t->a->block);
 memset(node_used,0,(size_t)per_insert*insert_count);
done:if(saved)t->a->io->free(t->a->io->context,saved);return rc;
}
static int object_a(Apfs*a,u64 physical,u8*b,unsigned type){
 if(!physical||!physical_range_a(a,physical,1)||abytes(a,physical*a->block,b,a->block)||checksum_a(b,a->block))return -1;
 u32 kind=al4(b+24);if((kind&0x38000000u)||(type&&(kind&65535)!=type)||!al8(b+16)||al8(b+16)>a->xid)return -1;return 0;
}
/* Decodes a TOC item using checked offsets into the containing node. */
static int record_a(const ANode*n,unsigned j,ARecord*r){
 if(j>=n->n)return -1;const u8*p=n->b+n->toc+j*((n->flags&4)?4:8);
 unsigned ko=al2(p),vo,kn,vn;
 if(n->flags&4){vo=al2(p+2);kn=n->keysize;vn=(n->flags&2)?n->valsize:8;}
 else{kn=al2(p+2);vo=al2(p+4);vn=al2(p+6);}
 if(!kn||!vn||vo==65535||vo>n->valbase||vn>vo||ko>n->valbase-n->keybase||kn>n->valbase-n->keybase-ko)return -1;
 unsigned key=n->keybase+ko,val=n->valbase-vo;if(key+kn>val)return -1;
 *r=(ARecord){n->b+key,n->b+val,kn,vn};return 0;
}
static int node_fields_a(Apfs*a,u8*b,ANode*n,unsigned keysize,unsigned valsize,int root,int expected,unsigned allowed){
 *n=(ANode){.b=b,.flags=al2(b+32),.level=al2(b+34),.n=al4(b+36),.toc=56+al2(b+40),.keysize=keysize,.valsize=valsize};
 if((n->flags&~allowed)||!!(n->flags&1)!=!!root||n->level>=APFS_DEPTH||(expected>=0&&n->level!=(unsigned)expected)||!!(n->flags&2)!=(n->level==0))return -1;
 unsigned tocbytes=al2(b+42),stride=(n->flags&4)?4:8;n->keybase=n->toc+tocbytes;n->valbase=a->block-((n->flags&1)?40:0);
 if(n->toc>n->valbase||tocbytes>n->valbase-n->toc||n->n>tocbytes/stride||!n->n)return -1;
 unsigned maxkey=n->keybase,minval=n->valbase;
 for(unsigned j=0;j<n->n;j++){ARecord r;if(record_a(n,j,&r))return -1;maxkey=MAX(maxkey,(unsigned)(r.k-b)+r.kn);minval=MIN(minval,(unsigned)(r.v-b));}
 if(maxkey>minval)return -1;return 0;
}
static int node_a(Apfs*a,u64 physical,u8*b,ANode*n,unsigned keysize,unsigned valsize,int root,int expected){
 if(object_a(a,physical,b,0)||((al4(b+24)&65535)!=2&&(al4(b+24)&65535)!=3))return -1;
 return node_fields_a(a,b,n,keysize,valsize,root,expected,7);
}
static int fs_node_a(Apfs*a,u64 physical,u8*b,ANode*n,int root,int expected,const u8*hash){
 if(!a->sealed)return node_a(a,physical,b,n,0,0,root,expected);
 if(!physical||!physical_range_a(a,physical,1)||abytes(a,physical*a->block,b,a->block))return -1;
 u8 actual[64];if(apfs_hash_a(a->hash_type,b,a->block,actual)!=a->hash_size||!hash||memcmp(actual,hash,a->hash_size))return -1;
 if(al2(b+32)&16){for(unsigned j=0;j<32;j++)if(b[j])return -1;}
 else if(checksum_a(b,a->block)||(al4(b+24)&0x38000000u)||!al8(b+16)||al8(b+16)>a->xid||((al4(b+24)&65535)!=2&&(al4(b+24)&65535)!=3))return -1;
 if(node_fields_a(a,b,n,0,0,root,expected,31)||(!root&&!(n->flags&8)))return -1;
 return 0;
}
static int omap_tree_a(Apfs*a,u64 object,u64*root){
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1;
 Apfs metadata=*a;metadata.xid=a->container_xid?a->container_xid:a->xid;
 if(!object_a(&metadata,object,b,11)&&!(al4(b+32)&~1u)&&(al4(b+40)&0xc0000000u)==0x40000000u){*root=al8(b+48);if(*root&&physical_range_a(a,*root,1))result=0;}
 a->io->free(a->io->context,b);return result;
}
/* Physical fixed-key OMAP B-tree lookup for greatest (OID, XID)<=target.
 * Reject deletion/encryption, and require one complete block. NOHEADER
 * mappings are usable only by the sealed, hash-checked FS node decoder. */
static int map_a(Apfs*a,u64 root,u64 oid,u64*physical){
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1,expected=-1;u64 seen[APFS_DEPTH];
 for(unsigned depth=0;depth<APFS_DEPTH;depth++){
  for(unsigned k=0;k<depth;k++)if(seen[k]==root)goto done;seen[depth]=root;ANode n;
  Apfs metadata=*a;metadata.xid=a->container_xid?a->container_xid:a->xid;
  if(node_a(&metadata,root,b,&n,16,16,depth==0,expected)||!(n.flags&4)||al4(b+28)!=11)goto done;
  if(!depth){const u8*f=b+a->block-40;if(al4(f+4)!=a->block||al4(f+8)!=16||al4(f+12)!=16||!(al4(f)&16))goto done;}
  int selected=-1;u64 lastid=0,lastxid=0;
  for(unsigned j=0;j<n.n;j++){
   ARecord r;if(record_a(&n,j,&r)||r.kn!=16)goto done;u64 id=al8(r.k),xid=al8(r.k+8);
   if(j&&(id<lastid||(id==lastid&&xid<=lastxid)))goto done;lastid=id;lastxid=xid;
   if(id<oid||(id==oid&&xid<=a->xid))selected=j;
  }
  if(selected<0)goto done;ARecord r;if(record_a(&n,selected,&r))goto done;
  if(n.flags&2){
   if(al8(r.k)!=oid||r.vn!=16||(al4(r.v)&~10u)||al4(r.v+4)!=a->block)goto done;
   *physical=al8(r.v+8);if(*physical&&physical_range_a(a,*physical,1))result=0;break;
  }
  if(r.vn!=8)goto done;root=al8(r.v);expected=n.level-1;
 }
done:a->io->free(a->io->context,b);return result;
}
/* Apple File System Reference: nx_xp_desc_base points to a physical,
 * fixed-key B-tree when the count's high bit is set. Keys are u64 logical
 * descriptor offsets, values prange_t {physical start, block count}. */
static int descriptor_a(Apfs*a,u64 tree,u64 index,u64 count,u64*physical){
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;
 u64 seen[APFS_DEPTH],upper=count;int result=-1,expected=-1;
 for(unsigned depth=0;depth<APFS_DEPTH;depth++){
  for(unsigned j=0;j<depth;j++)if(seen[j]==tree)goto done;seen[depth]=tree;ANode n;
  if(node_a(a,tree,b,&n,8,16,depth==0,expected)||!(n.flags&4))goto done;
  if(!depth){const u8*f=b+a->block-40;if(al4(f+4)!=a->block||al4(f+8)!=8||al4(f+12)!=16||!(al4(f)&16))goto done;}
  int selected=-1;u64 previous=0,end=0;
  for(unsigned j=0;j<n.n;j++){
   ARecord r;if(record_a(&n,j,&r)||r.kn!=8)goto done;u64 key=al8(r.k);
   if(key>=count||(j&&key<=previous)||(j&&(n.flags&2)&&key<end))goto done;previous=key;
   if(n.flags&2){if(r.vn!=16||!al8(r.v+8)||!arange(key,al8(r.v+8),upper)||!al8(r.v)||!physical_range_a(a,al8(r.v),al8(r.v+8)))goto done;end=key+al8(r.v+8);}
   if(key<=index)selected=j;
  }
  if(selected<0)goto done;ARecord r;if(record_a(&n,selected,&r))goto done;
  if(n.flags&2){u64 key=al8(r.k);if(index-key>=al8(r.v+8))goto done;*physical=al8(r.v)+index-key;result=0;break;}
  if((unsigned)selected+1<n.n){ARecord next;if(record_a(&n,selected+1,&next))goto done;upper=MIN(upper,al8(next.k));}
  if(r.vn!=8)goto done;tree=al8(r.v);expected=n.level-1;
 }
done:a->io->free(a->io->context,b);return result;
}
/* Resolve the current checkpoint's ephemeral Space Manager from its CPM chain.
 * Writer support is intentionally restricted to contiguous descriptor/data
 * rings; fragmented areas remain read-only until their MFEL trees are writable. */
static int checkpoint_spaceman_a(Apfs*a,const u8*nx,u64*physical,u32*bytes){
 if(!a||!nx||!physical||!bytes||al4(nx+36)!=a->block||al8(nx+40)!=a->blocks)return -1;
 u32 de=al4(nx+104),da=al4(nx+108),dc=de&0x7fffffffu,db=da&0x7fffffffu;
 u64 dbase=al8(nx+112),dbase_data=al8(nx+120),xid=al8(nx+16),spoid=al8(nx+152);
 u32 first=al4(nx+136),len=al4(nx+140);if((de|da)&0x80000000u||!dc||!db||!arange(dbase,dc,a->blocks)||!arange(dbase_data,db,a->blocks)||
    !xid||!spoid||first>=dc||len<2||len>dc)return -1;
 u64 map_count=0;int found=0;u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1;
 for(u32 m=0;m+1<len;m++){
  u32 index=(u32)(((u64)first+m)%dc);u64 block=dbase+index;
  if(abytes(a,block*a->block,b,a->block)||checksum_a(b,a->block)||
     al8(b+8)!=block||al8(b+16)!=xid||al4(b+24)!=(APFS_OBJECT_PHYSICAL|12)||al4(b+28)||al4(b+32)!=(m+2==len?APFS_CHECKPOINT_MAP_LAST:0))goto done;
  u32 n=al4(b+36);if(!n||n>(a->block-40)/40||map_count>UINT32_MAX-n)goto done;map_count+=n;
  for(u32 j=0;j<n;j++){
   const u8*r=b+40+j*40;u32 type=al4(r),sub=al4(r+4),size=al4(r+8),kind=type&0xffffu;
   u64 fs=al8(r+16),oid=al8(r+24),p=al8(r+32);if(type!=(APFS_OBJECT_EPHEMERAL|kind)||
      (kind!=2&&kind!=3&&kind!=5&&kind!=17&&kind!=18)||(sub&0xc0000000u)||al4(r+12)||!oid||!size||size%a->block||
      p<dbase_data||!arange(p-dbase_data,size/a->block,db))goto done;
   if(oid==spoid&&fs==0){if(kind!=5||sub||found)goto done;found=1;*physical=p;*bytes=size;}
  }
 }
 if(!found||!map_count||!physical_range_a(a,*physical,*bytes/a->block)||*bytes>dc*a->block)goto done;
 {u8*object=a->io->alloc(a->io->context,*bytes);if(!object)goto done;
  int bad=abytes(a,*physical*(u64)a->block,object,*bytes)||checksum_a(object,*bytes)||al8(object+8)!=spoid||al8(object+16)!=xid||
   al4(object+24)!=(APFS_OBJECT_EPHEMERAL|5)||al4(object+28)!=0;
  a->io->free(a->io->context,object);if(bad)goto done;
 }
 result=0;
done:a->io->free(a->io->context,b);if(result){*physical=0;*bytes=0;}return result;
}
#include "apfs_fusion.h"
static int container_a(Apfs*a,ForeignIo*i){
 memset(a,0,sizeof *a);if(!i||!i->read||!i->alloc||!i->free||i->sectors>~(u64)0/512)return -1;
 u8 first[512];if(i->sectors<8||i->read(i->context,0,1,first)||memcmp(first+32,"NXSB",4))return -1;
 a->io=i;a->fusion=!!(al8(first+64)&0x100);if(a->fusion&&i->sectors<=APFS_TIER2_BYTES/512)return -1;a->block=al4(first+36);a->blocks=al8(first+40);a->xid=~(u64)0;
 if(a->block<4096||a->block>65536||(a->block&(a->block-1))||!a->blocks||a->blocks>i->sectors/(a->block/512))return -1;
 u8*best=i->alloc(i->context,a->block),*b=i->alloc(i->context,a->block);int result=-1;
 if(!best||!b)goto done;
 if(abytes(a,0,best,a->block)||checksum_a(best,a->block)||(al4(best+24)&65535)!=1||!al8(best+16))goto done;
 u32 encoded=al4(best+104),count=encoded&0x7fffffffu;u64 base=al8(best+112);
 if(!count||count>1048576||(!(encoded&0x80000000u)&&!arange(base,count,a->blocks)))goto done;
 u8 uuid[16];memcpy(uuid,best+72,16);
 for(u32 k=0;k<count;k++){
  u64 block=base+k;
  if((encoded&0x80000000u)&&descriptor_a(a,base,k,count,&block))goto done;
  if(abytes(a,block*a->block,b,a->block))goto done;
  if(memcmp(b+32,"NXSB",4)||(al4(b+24)&65535)!=1||checksum_a(b,a->block))continue;
  if(al4(b+36)!=a->block||al8(b+40)!=a->blocks||memcmp(b+72,uuid,16))goto done;
  if(al8(b+16)>al8(best+16))memcpy(best,b,a->block);
 }
 if(memcmp(best+32,"NXSB",4)||al8(best+56)||(al8(best+64)&~0x102ull)||!(al8(best+64)&2)||al4(best+180)>APFS_VOLUMES)goto done;
 a->container_xid=a->xid=al8(best+16);
 if(!!(al8(best+64)&0x100)!=a->fusion)goto done;
 if(a->fusion){
  if(raw_bytes_a(a,APFS_TIER2_BYTES,b,a->block)||checksum_a(b,a->block)||(al4(b+24)&65535)!=1||!al8(b+16)||memcmp(b+32,"NXSB",4)||al4(b+36)!=a->block||al8(b+40)!=a->blocks||!(al8(b+64)&0x100)||memcmp(best+72,b+72,16)||(best[1280]^b[1280])!=128||memcmp(best+1281,b+1281,15))goto done;
  a->fusion_tree=al8(best+1352);if(!a->fusion_tree||a->fusion_tree>=APFS_TIER2_BYTES/a->block)goto done;
  u64 mapped,span;if(fusion_lookup_a(a,APFS_TIER2_BYTES/a->block,&mapped,&span))goto done;
 }
 for(unsigned j=0;j<APFS_VOLUMES;j++)a->fs_oid[j]=al8(best+184+j*8);
 if(omap_tree_a(a,al8(best+160),&a->container_omap))goto done;
 result=0;
done:if(best)i->free(i->context,best);if(b)i->free(i->context,b);return result;
}
/* Rebuild the ephemeral volume superblock for a checkpoint. The caller supplies
 * the replacement OMAP object's OID; a virtual catalog root keeps its OID (its
 * new physical mapping belongs in the volume OMAP), while a physical root
 * publishes paddr. */
static int volume_superblock_build_a(Apfs*a,const u8*old,u8*out,u64 volume_oid,u64 checkpoint_paddr,
 u64 xid,u64 new_omap_oid,u64 new_tree_root,u64 new_extref,u64 extra_blocks){
 if(!a||!old||!out||old==out||!volume_oid||!checkpoint_paddr||!xid||!new_omap_oid||!new_tree_root||
    !physical_range_a(a,checkpoint_paddr,1)||xid<=a->container_xid||checksum_a(old,a->block)||
    (al4(old+24)&0xffffu)!=13||al8(old+8)!=volume_oid||!al8(old+128)||memcmp(old+32,"APSB",4))return -1;
 u32 tree_type=al4(old+116);u64 old_root=al8(old+136);
 if((tree_type&0xffffu)!=2||(tree_type&0xb8000000u)||!old_root)return -1;
 int physical=!!(tree_type&APFS_OBJECT_PHYSICAL);
 if((physical&&!physical_range_a(a,new_tree_root,1))||(!physical&&(!new_tree_root||new_tree_root>APFS_ID_MASK)))return -1;
 memcpy(out,old,a->block);aw64(out+8,volume_oid);aw64(out+16,xid);aw64(out+128,new_omap_oid);aw64(out+136,new_tree_root);
 /* apfs_extentref_tree_oid (+0x90) must point at the COW copy of the physical
  * extent-reference tree, because that tree's root *is* its block number. */
 if(new_extref){if(!physical_range_a(a,new_extref,1))return -1;aw64(out+144,new_extref);}
 /* Blocks this operation newly occupied on the volume must be reflected in the
  * volume's allocation count, which apfsck cross-checks against the blocks it
  * actually reaches. The extent-reference root leaf is one of them. */
 if(extra_blocks){u64 c=al8(out+88);if(c>~(u64)0-extra_blocks)return -1;aw64(out+88,c+extra_blocks);}
 /* The volume superblock is a *virtual* object, mapped by the container OMAP
  * (mkapfs leaves o_type 0x0d, and apfsck resolves it through that OMAP). Only
  * the reaper, the Spaceman and the free-queue roots live in the checkpoint
  * data ring. */
 aw32(out+24,APFS_OBJECT_VIRTUAL|13);
 checksum_set_a(out,a->block);return checksum_a(out,a->block);
}
static int tx_stage_volume_superblock_a(ApfsTx*t,const u8*old,u64 volume_oid,u64 checkpoint_paddr,
 u64 xid,u64 new_omap_oid,u64 new_tree_root,u64 new_extref,u64 extra_blocks,ApfsCheckpointMapping*mapping,ApfsOmapInsert*insert){
 if(!t||!t->a||!t->entry||t->attempted||!old||!mapping||!insert||!checkpoint_paddr||t->count>t->capacity)return -1;
 u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);if(!copy)return -1;
 int rc=-1;
 if(volume_superblock_build_a(t->a,old,copy,volume_oid,checkpoint_paddr,xid,new_omap_oid,new_tree_root,new_extref,extra_blocks))goto done;
 /* A block inside the checkpoint data ring goes out as checkpoint data; anything
  * else is ordinary metadata. The compose path puts the volume superblock in the
  * data area and lets the container object map publish it, but a caller that
  * parks it in the ring gets ring semantics. */
 {u32 dda=al4(old+104),ddb=al4(old+108);int in_ring=0;
  if(!(dda&0x80000000u)&&!(ddb&0x80000000u)&&ddb){u64 base=al8(old+120);
   for(u32 k=0;k<ddb;k++)if(base+k==checkpoint_paddr)in_ring=1;}
  if(tx_stage_a(t,in_ring?APFS_TX_CHECKPOINT_DATA:APFS_TX_METADATA,checkpoint_paddr,copy))goto done;}
 /* The mapping describes what the caller's plan will carry: a ring object is an
  * ephemeral, an out-of-ring one is the virtual block the container map
  * publishes. */
 *mapping=(ApfsCheckpointMapping){.oid=volume_oid,.paddr=checkpoint_paddr,.size=t->a->block,
  .type=al4(copy+24),.fs_oid=0};
 /* The record this one supersedes lives at the old superblock's own xid; it has
  * to be retired in the same batch, or the container map keeps pointing at a
  * block nothing references and apfsck reports it as a leak. */
 *insert=(ApfsOmapInsert){.oid=volume_oid,.target_block=checkpoint_paddr,.retired_xid=al8(old+16)};rc=0;
done:t->a->io->free(t->a->io->context,copy);return rc;

}
/* Compose one full container checkpoint around a volume-OMAP COW update. Caller
 * supplies the volume tree edits and preselected OMAP COW slots; this helper
 * adds the replacement volume OMAP object and APSB mapping, then stages the
 * container OMAP, CPM, descriptor copy and NXSB publish as one rollback unit. */
static int tx_stage_volume_checkpoint_update_a(ApfsTx*t,const u8*oldnx,const u8*old_container_omap,u64 old_container_root,
 const u8*old_volume,const u8*old_volume_omap,u64 old_volume_root,
 const ApfsOmapInsert*volume_inserts,unsigned volume_insert_count,u64 new_volume_omap_paddr,
 u8**volume_node_out,u64*volume_node_oids,u64*volume_node_refs,u8*volume_node_used,unsigned volume_per_insert,
 const ApfsOmapInsert*container_inserts,unsigned container_insert_count,u64 new_container_omap_paddr,
 u8**container_node_out,u64*container_node_oids,u64*container_node_refs,u8*container_node_used,unsigned container_per_insert,
 u64 xid,u64 volume_superblock_paddr,u64 new_tree_root,u64 new_extref,u64 retire_cat_xid,const ApfsCheckpointPlan*plan,u64 desc_base,u32 desc_blocks,
 const ApfsCheckpointMapping*maps,unsigned map_count,u64 spaceman_oid,u64*new_volume_root,u64*new_container_root,int*container_root_grew){
 if(!t||!t->a||!t->entry||t->attempted||!oldnx||!old_container_omap||!old_volume||!old_volume_omap||!plan||!maps||!map_count||
    !volume_inserts||!volume_insert_count||!new_volume_omap_paddr||!volume_node_out||!volume_node_oids||!volume_node_refs||!volume_node_used||
    !volume_per_insert||!new_container_omap_paddr||!container_node_out||!container_node_oids||!container_node_refs||!container_node_used||
    !container_per_insert||!volume_superblock_paddr||!new_tree_root||!spaceman_oid||!new_volume_root||!new_container_root||!container_root_grew||
    (container_insert_count&&!container_inserts)||volume_insert_count>SIZE_MAX/volume_per_insert||
    ((u64)container_insert_count+2)>SIZE_MAX/container_per_insert||
    ((u64)container_insert_count+2)>SIZE_MAX/sizeof(ApfsOmapInsert)||map_count==UINT32_MAX||
    (u64)map_count+1>SIZE_MAX/sizeof(ApfsCheckpointMapping)||
    al8(old_volume+128)!=al8(old_volume_omap+8)||al8(old_volume_omap+48)!=old_volume_root){return -1;}
 if(container_insert_count>(~0u)-2u)return -1;
 size_t slots=(size_t)(container_insert_count+2)*container_per_insert;
 if(slots>SIZE_MAX/sizeof(u8*)||t->count>SIZE_MAX/t->a->block||t->reserved_count>t->reserved_capacity)return -1;
 *new_volume_root=0;*new_container_root=0;*container_root_grew=0;
 memset(volume_node_used,0,(size_t)volume_insert_count*volume_per_insert);memset(container_node_used,0,slots);
 size_t saved_bytes=(size_t)t->count*t->a->block,reserved_bytes=(size_t)t->reserved_count*sizeof(u64);
 u8*saved=saved_bytes?t->a->io->alloc(t->a->io->context,saved_bytes):NULL;
 u64*saved_reserved=reserved_bytes?t->a->io->alloc(t->a->io->context,reserved_bytes):NULL;
 ApfsOmapInsert*all_inserts=t->a->io->alloc(t->a->io->context,(size_t)(container_insert_count+2)*sizeof *all_inserts);
 ApfsCheckpointMapping*all_maps=t->a->io->alloc(t->a->io->context,(size_t)(map_count+1)*sizeof *all_maps);
 if((saved_bytes&&!saved)||(reserved_bytes&&!saved_reserved)||!all_inserts||!all_maps){
  if(saved)t->a->io->free(t->a->io->context,saved);if(saved_reserved)t->a->io->free(t->a->io->context,saved_reserved);
  if(all_inserts)t->a->io->free(t->a->io->context,all_inserts);if(all_maps)t->a->io->free(t->a->io->context,all_maps);return -1;
 }
 unsigned initial=t->count,reserved_initial=t->reserved_count;for(unsigned j=0;j<initial;j++)memcpy(saved+(size_t)j*t->a->block,t->entry[j].data,t->a->block);
 if(reserved_bytes)memcpy(saved_reserved,t->reserved,reserved_bytes);
 u64 volume_root=0,container_root=0;unsigned volume_nodes=0;int container_grew=0,rc=-1;
 /* Every insert has to name a block this transaction stages. Checking it here,
  * before any reservation is taken, keeps the refusal cheap and leaves the
  * caller's ledger exactly as it was. */
 for(unsigned j=0;j<container_insert_count;j++){
  int staged=0;for(unsigned k=0;k<initial;k++)if(t->entry[k].block==container_inserts[j].target_block)staged=1;
  if(!container_inserts[j].oid||!staged)goto rollback;
 }
 /* All classes are reserved before either OMAP batch starts, so neither batch
  * can mistake the other batch's reservations for an incomplete allocation. */
 for(unsigned j=0;j<volume_insert_count;j++)if(tx_reserve_exact_a(t,volume_inserts[j].target_block))goto rollback;
 for(size_t j=0;j<(size_t)volume_insert_count*volume_per_insert;j++)if(tx_reserve_exact_a(t,volume_node_refs[j]))goto rollback;
 if(tx_reserve_exact_a(t,new_volume_omap_paddr))goto rollback;
 for(unsigned j=0;j<container_insert_count;j++)if(tx_reserve_exact_a(t,container_inserts[j].target_block))goto rollback;
 for(size_t j=0;j<slots;j++)if(tx_reserve_exact_a(t,container_node_refs[j]))goto rollback;
 if(tx_reserve_exact_a(t,new_container_omap_paddr)||tx_reserve_exact_a(t,volume_superblock_paddr))goto rollback;
 {ApfsOmapInsert*tmp=t->a->io->alloc(t->a->io->context,(size_t)volume_insert_count*sizeof *tmp);
  if(!tmp)goto rollback;memcpy(tmp,volume_inserts,(size_t)volume_insert_count*sizeof *tmp);
  if(retire_cat_xid&&volume_insert_count)tmp[0].retired_xid=retire_cat_xid;
  if(tx_stage_omap_mappings_batch_a(t,old_volume_omap,new_volume_omap_paddr,old_volume_root,xid,tmp,volume_insert_count,
      volume_node_out,volume_node_oids,volume_node_refs,volume_node_used,volume_per_insert,&volume_nodes,&volume_root)||!volume_nodes){
   t->a->io->free(t->a->io->context,tmp);goto rollback;}
  t->a->io->free(t->a->io->context,tmp);
  {unsigned u=0;for(unsigned j=0;j<volume_insert_count*volume_per_insert;j++)if(volume_node_used[j])u++;
   }}
 if(tx_stage_volume_superblock_a(t,old_volume,al8(old_volume+8),volume_superblock_paddr,xid,new_volume_omap_paddr,new_tree_root,new_extref,1,&all_maps[map_count],&all_inserts[container_insert_count]))goto rollback;
 /* The volume superblock joins the container's map directly after the caller's
  * inserts, so the batch carries no gaps. */
 for(unsigned j=0;j<container_insert_count;j++)all_inserts[j]=container_inserts[j];
 for(unsigned j=0;j<map_count;j++)all_maps[j]=maps[j];
 if(tx_stage_omap_checkpoint_a(t,oldnx,old_container_omap,old_container_root,all_inserts,container_insert_count+1,xid,
      new_container_omap_paddr,container_node_out,container_node_oids,container_node_refs,container_node_used,container_per_insert,
      &container_root,&container_grew,plan,desc_base,desc_blocks,all_maps,(plan->data_len>map_count?map_count+1:map_count),spaceman_oid))goto rollback;
 *new_volume_root=volume_root;*new_container_root=container_root;*container_root_grew=container_grew;rc=0;goto done;
rollback:for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved_initial;for(unsigned j=0;j<initial;j++)memcpy(t->entry[j].data,saved+(size_t)j*t->a->block,t->a->block);
 if(reserved_bytes)memcpy(t->reserved,saved_reserved,reserved_bytes);
 memset(volume_node_used,0,(size_t)volume_insert_count*volume_per_insert);memset(container_node_used,0,slots);
done:if(saved)t->a->io->free(t->a->io->context,saved);if(saved_reserved)t->a->io->free(t->a->io->context,saved_reserved);
 t->a->io->free(t->a->io->context,all_inserts);t->a->io->free(t->a->io->context,all_maps);return rc;
}
static int volume_object_a(Apfs*a,u64 p,u64 expected){
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1;
 a->sealed=0;a->fext=a->snap_meta=0;a->snapshot_catalog=0;
 if(object_a(a,p,b,13)||(expected&&al8(b+8)!=expected)||memcmp(b+32,"APSB",4)||!(al8(b+264)&1)||(al8(b+56)&~41ull)||al8(b+48))goto done;
 a->features=al8(b+56);a->optional=al8(b+40);a->role=al2(b+964);memcpy(a->group,b+1008,16);memcpy(a->uuid,b+240,16);
 u64 root_oid=al8(b+136),omap_oid=al8(b+128),integrity=al8(b+1024),fext=al8(b+1032);u32 treetype=al4(b+116),snaptype=al4(b+124),fexttype=al4(b+1040);
 if((treetype&65535)!=2||(treetype&0xb8000000u))goto done;a->physical=!!(treetype&0x40000000u);a->tree_oid=root_oid;
 if(omap_tree_a(a,omap_oid,&a->volume_omap))goto done;
 a->extref=al8(b+144);a->snap_meta=al8(b+152);a->snap_physical=!!(snaptype&0x40000000u);
 if(a->snap_meta&&((snaptype&65535)!=2||(snaptype&0xb8000000u)))goto done;
 a->sealed=!!(a->features&32);
 if(a->sealed){
  if(!integrity||!fext||(fexttype&65535)!=2||(fexttype&0xb8000000u))goto done;
  a->fext_physical=!!(fexttype&0x40000000u);a->fext=fext;
  u64 physical;if(map_a(a,a->volume_omap,integrity,&physical)||object_a(a,physical,b,30)||al4(b+32)<1||al4(b+32)>2||al4(b+36)||al8(b+48))goto done;
  a->hash_type=al4(b+40);a->hash_size=a->hash_type==1||a->hash_type==2?32:a->hash_type==3?48:a->hash_type==4?64:0;u32 at=al4(b+44);
  if(!a->hash_size||at<120||!arange(at,a->hash_size,a->block))goto done;memcpy(a->root_hash,b+at,a->hash_size);
 }else if(integrity||fext)goto done;
 if(a->physical)a->root=root_oid;else if(map_a(a,a->volume_omap,root_oid,&a->root))goto done;
 ANode node;if(fs_node_a(a,a->root,b,&node,1,-1,a->root_hash)||node.flags&4||(!(node.flags&16)&&al4(b+28)!=14))goto done;
 const u8*info=b+a->block-40;if(al4(info+4)!=a->block||!!(al4(info)&16)!=a->physical||!al8(info+32)||al8(info+32)>a->blocks)goto done;
 if(a->sealed&&(al4(info)&0x180)!=0x180)goto done;
 result=0;
 done:a->io->free(a->io->context,b);return result;
}
static int volume_a(Apfs*a,unsigned slot){
 if(slot>=APFS_VOLUMES||!a->fs_oid[slot])return -1;a->xid=a->container_xid;a->snapshot_xid=0;u64 p;
 return map_a(a,a->container_omap,a->fs_oid[slot],&p)?-1:volume_object_a(a,p,a->fs_oid[slot]);
}
/* Walk one virtual filesystem tree. Budgets are corruption guards, not a
 * file/image byte limit. Only the current recursion path keeps node buffers. */
typedef struct {Apfs*a;u64 path[APFS_DEPTH],remaining;int(*visit)(Apfs*,const ARecord*,void*);void*arg;int filtered;u64 oid;unsigned type;} AWalk;
static int primary_a(const ARecord*r,u64 oid,unsigned type){
 u64 id=al8(r->k)&APFS_ID_MASK;unsigned kind=al8(r->k)>>60;
 return id<oid?-1:id>oid?1:kind<type?-1:kind>type?1:0;
}
static int walk_node_a(AWalk*w,u64 physical,unsigned depth,int expected,const u8*hash){
 Apfs*a=w->a;if(depth>=APFS_DEPTH||!w->remaining--)return -1;
 for(unsigned k=0;k<depth;k++)if(w->path[k]==physical)return -1;w->path[depth]=physical;
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;ANode n;int result=-1;
 if(fs_node_a(a,physical,b,&n,!depth,expected,hash)||n.flags&4)goto done;
 if(!depth){u64 nodes=al8(b+a->block-8);if(!nodes||nodes>a->blocks)goto done;w->remaining=nodes-1;}
 /* Pruning is valid only for nondecreasing object/type fence keys. */
 u64 last_id=0;unsigned last_type=0;
 for(unsigned j=0;j<n.n;j++){ARecord r;if(record_a(&n,j,&r)||r.kn<8)goto done;u64 id=al8(r.k)&APFS_ID_MASK;unsigned type=al8(r.k)>>60;
  if(j&&(id<last_id||(id==last_id&&type<last_type)))goto done;last_id=id;last_type=type;
 }
 for(unsigned j=0;j<n.n;j++){
  result=-1;ARecord r;if(record_a(&n,j,&r)||r.kn<8)goto done;
  if(w->filtered){
   int cmp=primary_a(&r,w->oid,w->type);
   if(n.flags&2){if(cmp)continue;}
   else{
    if(cmp>0)continue;
    if(j+1<n.n){ARecord next;if(record_a(&n,j+1,&next)||next.kn<8)goto done;
     /* Include the predecessor at an equal primary-key boundary: suffix
      * keys for the same object/type may straddle several child nodes. */
     if(primary_a(&next,w->oid,w->type)<0)continue;
    }
   }
  }
  if(n.flags&2){result=w->visit(a,&r,w->arg);if(result)goto done;}
  else{if(!a->sealed?r.vn!=8:(r.vn!=72&&r.vn!=8+a->hash_size))goto done;u64 next=al8(r.v);
   /* Apple sealed trees encode child OIDs relative to the tree root OID;
    * SHA256 nodes on genuine macOS store40 bytes, not always padded72. */
   if(a->sealed){if(next>~(u64)0-a->tree_oid)goto done;next+=a->tree_oid;}if(!a->physical&&map_a(a,a->volume_omap,next,&next))goto done;
   result=walk_node_a(w,next,depth+1,n.level-1,a->sealed?r.v+8:NULL);if(result)goto done;
  }
 }result=0;
done:a->io->free(a->io->context,b);return result;
}
static int walk_key_a(Apfs*a,u64 oid,unsigned type,int(*visit)(Apfs*,const ARecord*,void*),void*arg){
 AWalk w={.a=a,.remaining=a->blocks,.visit=visit,.arg=arg,.filtered=1,.oid=oid,.type=type};
 {int rr=walk_node_a(&w,a->root,0,-1,a->sealed?a->root_hash:NULL);
  if(rr){
         }
  return rr;}
}
static int walk_all_a(Apfs*a,int(*visit)(Apfs*,const ARecord*,void*),void*arg){
 AWalk w={.a=a,.remaining=a->blocks,.visit=visit,.arg=arg};return walk_node_a(&w,a->root,0,-1,a->sealed?a->root_hash:NULL);
}
static int key_a(const ARecord*r,u64 id,unsigned type){return r->kn>=8&&(al8(r->k)&APFS_ID_MASK)==id&&(al8(r->k)>>60)==type;}
typedef struct {u64 id;AFile*f;int found;} InodeQ;
static int inode_visit_a(Apfs*a,const ARecord*r,void*arg){
 (void)a;InodeQ*q=arg;if(!key_a(r,q->id,3))return 0;
 if(q->found||r->kn!=8||r->vn<92)return -1;const u8*v=r->v;
 AFile*f=q->f;*f=(AFile){.id=q->id,.stream=al8(v+8),.mode=al2(v+80),.bsd=al4(v+68),.flags=al8(v+48)};f->dir=(f->mode&0170000)==0040000;
 f->symlink=(f->mode&0170000)==0120000;
 f->special=(!f->dir&&!f->symlink&&(f->mode&0170000)!=0100000)||(al8(v+48)&0x80);
 if(r->vn>92){
  const u8*x=v+92;unsigned bytes=r->vn-92;if(bytes<4)return -1;unsigned count=al2(x),used=al2(x+2),at=4+count*4;if(at>bytes||used>bytes-at)return -1;unsigned end=at+used;int has_stream=0;
  for(unsigned j=0;j<count;j++){unsigned size=al2(x+4+j*4+2);if(at>end||size>end-at)return -1;
   if(x[4+j*4]==8){if(has_stream++||size!=40||al8(x+at+16))return -1;f->size=al8(x+at);}
   at+=(size+7)&~7u;
  }
 }
 if((f->bsd&0x20)&&(f->flags&0x40000))f->size=al8(v+84);
 q->found=1;return 0;
}
static int compressed_size_a(Apfs*,AFile*);
static int inode_a(Apfs*a,u64 id,AFile*f){InodeQ q={.id=id,.f=f};if(walk_key_a(a,id,3,inode_visit_a,&q)||!q.found)return -1;return f->bsd&0x20?compressed_size_a(a,f):0;}
/* Copy one supported regular-file inode value while changing its stream sizes
 * and modification/change timestamps. Unknown xfields stay fail-closed. */
static int inode_stream_size_edit_a(Apfs*a,const u8*old,unsigned old_len,u8*out,unsigned capacity,
 u64 new_size,u64 allocated_size,u64 timestamp_ns){
 if(!a||!a->block||!old||!out||old==out||old_len>capacity||old_len<96||
    (al2(old+80)&0170000)!=0100000||al4(old+68)||
    (al8(old+48)&APFS_INODE_REFUSED_FLAGS)||!al8(old+8)||
    allocated_size<new_size||(allocated_size%a->block))return -1;
 unsigned bytes=old_len-92,count=al2(old+92),used=al2(old+94),at=4+count*4;
 if(!count||bytes<4||at>bytes||used>bytes-at)return -1;unsigned end=at+used,streams=0,stream_off=0;
 for(unsigned j=0;j<count;j++){
  const u8*d=old+96+j*4;unsigned size=al2(d+2);if(at>end||size>end-at)return -1;
  /* An inode carries several xfields (NAME, DSTREAM, ...). Only the DSTREAM is
   * this function's business; the rest are walked over untouched, and their
   * flag byte means nothing here (NAME carries IN_USE/CHILDREN bits). */
  if(d[0]==8){
   /* x_flags must be the system-field bit; apfsck enforces it, and the copy of
    * an inode this writer produces has to survive that check unchanged. */
   /* The DSTREAM descriptor may carry the data-stream xfield flag; a zero flag
    * means the same field written without it. Anything else there is a different
    * field wearing the DSTREAM number. The stream may already hold a size: a file
    * gets its DSTREAM when it is created, and every later write re-edits it. */
   if(size!=40||(d[1]&&d[1]!=0x20)||streams++)return -1;
   stream_off=92+at;
  }
  at+=(size+7)&~7u;if(at>end)return -1;
 }
 if(at!=end||92+end!=old_len||streams!=1)return -1;
 memcpy(out,old,old_len);aw64(out+24,timestamp_ns);aw64(out+32,timestamp_ns);
 aw64(out+stream_off,new_size);aw64(out+stream_off+8,allocated_size);return 0;
}
static int utf8_a(const u8*s,unsigned n){
 if(!n||s[n-1]||n>1021)return -1;for(unsigned j=0;j+1<n;){u8 c=s[j++];if(!c||c=='/'||c<32)return -1;if(c<128)continue;unsigned more;u32 v,min;
  if(c>=0xc2&&c<=0xdf){more=1;v=c&31;min=128;}else if(c>=0xe0&&c<=0xef){more=2;v=c&15;min=2048;}else if(c>=0xf0&&c<=0xf4){more=3;v=c&7;min=65536;}else return -1;
  if(more>n-1-j)return -1;while(more--){c=s[j++];if((c&0xc0)!=0x80)return -1;v=v*64+(c&63);}if(v<min||v>0x10ffff||(v>=0xd800&&v<=0xdfff))return -1;
 }return 0;
}
static int same_a(Apfs*a,const char*x,const char*y){return apple_name_equal(a->io,x,y,a->features&1?APPLE_NAME_APFS_FOLD:a->features&8?APPLE_NAME_APFS_NORMAL:APPLE_NAME_EXACT);}
/* Catalog B-tree order is (object ID, record type, type-specific number,
 * then original name bytes for hashed directory records). */
static int catalog_key_compare_a(const u8*x,unsigned xn,const u8*y,unsigned yn,void*arg){
 (void)arg;if(xn<8||yn<8)return xn<yn?-1:xn>yn?1:0;u64 xa=al8(x),ya=al8(y),xi=xa&APFS_ID_MASK,yi=ya&APFS_ID_MASK;unsigned xt=xa>>60,yt=ya>>60;
 if(xi!=yi)return xi<yi?-1:1;if(xt!=yt)return xt<yt?-1:1;
 if(xt==9){if(xn<13||yn<13)return xn<yn?-1:xn>yn?1:0;u32 xf=al4(x+8)&0xfffffc00u,yf=al4(y+8)&0xfffffc00u;if(xf!=yf)return xf<yf?-1:1;
  unsigned xl=al4(x+8)&1023u,yl=al4(y+8)&1023u;if(!xl||!yl||xl!=xn-12||yl!=yn-12)return xl<yl?-1:xl>yl?1:0;
  /* Hash collisions are ordered by original UTF-8 name, not by the packed
   * length field (which is only validation metadata). */
  unsigned n=MIN(xl,yl);int c=memcmp(x+12,y+12,n);return c?c<0?-1:1:xl<yl?-1:xl>yl?1:0;
 }
 if(xt==8){if(xn!=16||yn!=16)return xn<yn?-1:xn>yn?1:0;u64 xp=al8(x+8),yp=al8(y+8);return xp<yp?-1:xp>yp?1:0;}
 unsigned n=MIN(xn,yn);int c=memcmp(x+8,y+8,n-8);return c?c<0?-1:1:xn<yn?-1:xn>yn?1:0;
}
static int catalog_drec_key_a(Apfs*a,u64 parent,const char*name,u8*out,unsigned capacity,unsigned*length){
 if(!a||!name||!out||!length||!parent||parent>APFS_ID_MASK||!(a->features&9))return -1;size_t n=strlen(name)+1;if(n<2||n>1023||12+n>capacity||utf8_a((const u8*)name,n))return -1;
 u32 hash;if(apple_name_hash22(a->io,name,a->features&1?APPLE_NAME_APFS_FOLD:APPLE_NAME_APFS_NORMAL,&hash))return -1;
 aw64(out,parent|((u64)9<<60));aw32(out+8,(hash<<10)|(u32)n);memcpy(out+12,name,n);*length=12+n;return 0;
}
static int catalog_drec_value_build_a(u64 file_id,u64 date_added,unsigned type,u8*out,unsigned capacity,unsigned*length){
 if(!file_id||file_id>APFS_ID_MASK||(type!=4&&type!=8)||!out||!length||capacity<18)return -1;
 aw64(out,file_id);aw64(out+8,date_added);aw16(out+16,(u16)type);*length=18;return 0;
}
static int catalog_drec_leaf_edit_a(Apfs*a,const u8*old,u8*out,u64 new_oid,u64 xid,int root,
 u64 parent,const char*name,u64 file_id,u64 date_added,unsigned type,int remove){
 if(!a||!old||!out)return -1;u8 key[1035],value[18];unsigned kn=0,vn=0;
 if(catalog_drec_key_a(a,parent,name,key,sizeof key,&kn)||(!remove&&catalog_drec_value_build_a(file_id,date_added,type,value,sizeof value,&vn)))return -1;
 return btree_leaf_edit_a(a,old,out,new_oid,xid,root,0,0,0,remove,key,kn,remove?NULL:value,vn,catalog_key_compare_a,NULL);
}
typedef struct {const u8*key,*value;unsigned key_len,value_len,op;} ApfsCatalogMutation;
enum {APFS_CATALOG_INSERT=1,APFS_CATALOG_REPLACE=2,APFS_CATALOG_REMOVE=3};
/* Compose a set of DREC/inode/extent changes into one root-leaf COW node. This
 * rejects internal roots, unsupported catalog record classes, duplicates and
 * overflow rather than publishing a partially-applied mutation set. */
static int catalog_root_leaf_mutation_build_a(Apfs*a,const u8*old,u8*out,u64 new_oid,u64 xid,
 const ApfsCatalogMutation*mut,unsigned mutations){
 if(!a||!old||!out||old==out||!new_oid||!xid||xid<=al8(old+16)||!mut||!mutations||
    checksum_a(old,a->block)||(al4(old+28)!=14)||((al4(old+24)&0xffffu)!=2&&(al4(old+24)&0xffffu)!=3))return -1;
 ANode n;if(node_fields_a(a,(u8*)old,&n,0,0,1,0,7)||n.level||n.flags&4)return -1;
 if(mutations>65535-n.n||n.n>SIZE_MAX/sizeof(AWriteRecord))return -1;
 size_t cap=(size_t)n.n+mutations;if(cap>SIZE_MAX/sizeof(AWriteRecord))return -1;
 AWriteRecord*rows=a->io->alloc(a->io->context,cap*sizeof *rows);if(!rows)return -1;unsigned count=n.n;int rc=-1;
 for(unsigned i=0;i<n.n;i++){ARecord r;if(record_a(&n,i,&r)||r.kn<8||!r.vn||(i&&catalog_key_compare_a(rows[i-1].k,rows[i-1].kn,r.k,r.kn,NULL)>=0))goto done;rows[i]=(AWriteRecord){r.k,r.v,r.kn,r.vn};}
 for(unsigned m=0;m<mutations;m++){
  const ApfsCatalogMutation*x=&mut[m];if(!x->key||x->key_len<8||x->op<APFS_CATALOG_INSERT||x->op>APFS_CATALOG_REMOVE)goto done;
  u64 kind=al8(x->key)>>60;if((kind==3&&x->key_len!=8)||(kind==8&&(x->key_len!=16||(x->op!=APFS_CATALOG_REMOVE&&x->value_len!=24)))||
     (kind==9&&(x->key_len<13||(x->op!=APFS_CATALOG_REMOVE&&x->value_len<18)))||
     (kind==6&&(x->key_len!=8||(x->op!=APFS_CATALOG_REMOVE&&x->value_len!=4)))||
     (kind!=3&&kind!=6&&kind!=8&&kind!=9)||
     (x->op!=APFS_CATALOG_REMOVE&&(!x->value||!x->value_len))||(x->op==APFS_CATALOG_REMOVE&&(x->value||x->value_len)))goto done;
  for(unsigned j=0;j<m;j++)if(!catalog_key_compare_a(mut[j].key,mut[j].key_len,x->key,x->key_len,NULL))goto done;
  unsigned pos=0;while(pos<count&&catalog_key_compare_a(rows[pos].k,rows[pos].kn,x->key,x->key_len,NULL)<0)pos++;
  int found=pos<count&&!catalog_key_compare_a(rows[pos].k,rows[pos].kn,x->key,x->key_len,NULL);
  if((x->op==APFS_CATALOG_INSERT&&found)||(x->op!=APFS_CATALOG_INSERT&&!found))goto done;
  if(x->op==APFS_CATALOG_REMOVE){if(count==1)goto done;for(unsigned j=pos;j+1<count;j++)rows[j]=rows[j+1];count--;}
  else if(found)rows[pos]=(AWriteRecord){x->key,x->value,x->key_len,x->value_len};
  else{for(unsigned j=count;j>pos;j--)rows[j]=rows[j-1];rows[pos]=(AWriteRecord){x->key,x->value,x->key_len,x->value_len};count++;}
 }
 {const u8*footer=old+a->block-40;rc=btree_node_build_a(out,a->block,new_oid,xid,14,APFS_OBJECT_EPHEMERAL,1,0,0,0,0,al4(footer),al8(footer+32),rows,count);}
 done:a->io->free(a->io->context,rows);return rc;
}
static int tx_stage_catalog_root_leaf_mutations_a(ApfsTx*t,const u8*old,u64 tree_oid,u64 new_paddr,u64 xid,
 const ApfsCatalogMutation*mut,unsigned mutations,u8*scratch,ApfsOmapInsert*insert){
 if(!t||!t->a||!old||!scratch||!insert||!tree_oid||!new_paddr||!mutations||t->attempted)return -1;
 unsigned reserved=t->reserved_count,initial=t->count;u8*node=t->a->io->alloc(t->a->io->context,t->a->block);if(!node)return -1;int rc=-1;
 if(catalog_root_leaf_mutation_build_a(t->a,old,node,tree_oid,xid,mut,mutations))goto done;
 aw32(node+24,al4(node+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(node,t->a->block);
 if(tx_reserve_exact_a(t,new_paddr)||tx_stage_a(t,APFS_TX_METADATA,new_paddr,node))goto rollback;
 memcpy(scratch,node,t->a->block);*insert=(ApfsOmapInsert){tree_oid,new_paddr};rc=0;goto done;
 rollback:for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);t->count=initial;t->reserved_count=reserved;
 done:t->a->io->free(t->a->io->context,node);return rc;
}
/* Rebuild the physical extent-reference tree with one more record. The tree is
 * a single root leaf with variable-length keys whose id field is the physical
 * block the record covers, so the record for a freshly allocated run is simply
 * an insert keyed by that block. apfsck builds its in-memory extent table from
 * exactly this tree (parse_phys_ext_record) and then rebukes every logical
 * extent it cannot find there, so a write that allocates blocks without
 * publishing them here leaves the volume inconsistent. */
typedef struct {u64 paddr;u64 blocks;} ApfsPhysExtRec;
static int extentref_leaf_add_a(Apfs*a,const u8*old,u8*out,u64 new_oid,u64 xid,
                                u64 paddr,u64 blocks,u64 owner,u32 refcnt){
 if(!a||!a->io||!old||!out||old==out||!new_oid||!xid||!paddr||!blocks||
    checksum_a(old,a->block)||!al8(old+16)||xid<=al8(old+16)||al4(old+28)!=APFS_OBJ_SUBTYPE_BLOCKREF||
    ((al4(old+24)&0xffffu)!=2&&(al4(old+24)&0xffffu)!=3))return -1;
 /* An extent-reference tree starts life empty: mkapfs writes it with no records
  * at all, and node_fields_a rejects empty nodes. Read the header fields
  * directly so the first record can be added to such a tree. */
 ANode n;n.b=(u8*)old;n.flags=al2(old+32);n.level=al2(old+34);n.n=al4(old+36);
 n.toc=56+al2(old+40);n.keybase=n.toc+al2(old+42);n.valbase=a->block-40;n.keysize=0;n.valsize=0;
 if(!(n.flags&1)||n.level||(n.flags&4)||n.toc>n.valbase||al2(old+42)>n.valbase-n.toc)return -1;
 unsigned capacity=n.n+1;if(capacity>65535||capacity>SIZE_MAX/sizeof(AWriteRecord))return -1;
 AWriteRecord*rows=a->io->alloc(a->io->context,(size_t)capacity*sizeof *rows);if(!rows)return -1;
 int rc=-1;unsigned count=n.n;
 for(unsigned j=0;j<count;j++){
  ARecord r;if(record_a(&n,j,&r)||r.kn!=8||r.vn!=sizeof(u64)*2+sizeof(u32))goto done;
  rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};
  if(j&&(al8(rows[j-1].k)&APFS_ID_MASK)>=(al8(r.k)&APFS_ID_MASK))goto done;
 }
 /* The key's id is the physical block the record covers and the type nibble is
  * APFS_TYPE_EXTENT, which apfsck checks before it will consider the record. */
 u8 key[8],val[20];aw64(key,paddr|((u64)APFS_TYPE_EXTENT<<60));aw64(val,blocks|((u64)1<<60));aw64(val+8,owner);aw32(val+16,refcnt);
 {unsigned at=0;while(at<count&&(al8(rows[at].k)&APFS_ID_MASK)<paddr)at++;
  if(at<count&&(al8(rows[at].k)&APFS_ID_MASK)==paddr)goto done;
  for(unsigned j=count;j>at;j--)rows[j]=rows[j-1];rows[at]=(AWriteRecord){key,val,8,sizeof val};count++;}
 {u32 info=al4(old+a->block-40);u64 nodes=al8(old+a->block-8);
  rc=btree_node_build_a(out,a->block,new_oid,xid,APFS_OBJ_SUBTYPE_BLOCKREF,APFS_OBJECT_PHYSICAL,1,0,0,0,0,info,nodes,rows,count);}
done:a->io->free(a->io->context,rows);return rc;
}
/* Stage one physical-extent record for a freshly allocated run.
 *
 * The extent-reference tree is a *physical* tree: its root OID is the block that
 * holds it, so a COW copy is published by writing the rebuilt node to a reserved
 * block and letting the volume superblock point at that block instead. apfsck
 * populates its in-memory extent table from this tree alone and then rebukes
 * every logical extent it cannot find there, so allocating user data without
 * publishing a record leaves the volume inconsistent even though every other
 * structure checks out. */
static int tx_stage_extentref_add_a(ApfsTx*t,const u8*extref_root,u64 paddr,u64 blocks,u64 owner,u32 refcnt,
                                    u64 new_paddr,u64 xid,u64*new_root){
 if(!t||!t->a||!t->entry||t->attempted||!extref_root||!paddr||!blocks||!new_paddr||!xid||!new_root||
    new_paddr==paddr||t->count>t->capacity)return -1;
 u8*node=t->a->io->alloc(t->a->io->context,t->a->block);if(!node)return -1;
 unsigned reserved_at=t->reserved_count,initial=t->count;int rc=-1;
 if(extentref_leaf_add_a(t->a,extref_root,node,new_paddr,xid,paddr,blocks,owner,refcnt))goto done;
 if(tx_reserve_exact_a(t,new_paddr)||tx_stage_a(t,APFS_TX_METADATA,new_paddr,node))goto rollback;
 *new_root=new_paddr;rc=0;goto done;
rollback:for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data){t->a->io->free(t->a->io->context,t->entry[j].data);}
 t->count=initial;t->reserved_count=reserved_at;
done:t->a->io->free(t->a->io->context,node);return rc;
}
typedef struct {Apfs*a;u64 omap;int physical;} ApfsTreeReader;
static int catalog_tree_ref_read_a(void*x,u64 ref,u8*out){
 ApfsTreeReader*r=x;if(!r||!r->a||!out)return -1;u64 physical=ref;
 if(!r->physical&&map_a(r->a,r->omap,ref,&physical))return -1;
 if(!physical_range_a(r->a,physical,1)||physical>~(u64)0/r->a->block)return -1;
 return abytes(r->a,physical*r->a->block,out,r->a->block);
}
static int catalog_path_edit_plan_a(Apfs*a,u64 root_ref,int physical,u64 omap_root,u64 xid,
 const u8*key,unsigned key_len,const u8*value,unsigned value_len,int remove,
 u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*new_root,int*root_grew){
 if(!a||!root_ref||!key||!key_len||(!remove&&(!value||!value_len))||!out||!oids||!refs||!used||!new_root||!root_grew||
    (!physical&&!omap_root)||xid<=a->xid)return -1;
 ApfsTreeReader reader={a,omap_root,physical};u8*nodes[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;int rc=-1;
 if(btree_path_find_a(a,root_ref,physical,0,0,0,key,key_len,catalog_key_compare_a,NULL,catalog_tree_ref_read_a,&reader,
    nodes,oldrefs,slots,APFS_DEPTH,&depth))return -1;
 for(unsigned j=0;j<depth;j++)if(al4(nodes[j]+28)!=14||al8(nodes[j]+8)!=oldrefs[j])goto done;
 rc=btree_path_edit_split_a(a,(const u8*const*)nodes,oldrefs,slots,depth,0,0,0,xid,remove,key,key_len,value,value_len,
    catalog_key_compare_a,NULL,out,oids,refs,used,capacity,new_root,root_grew);
 if(rc)goto done;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  if(oids[j]!=refs[j]||al4(out[j]+28)!=14||checksum_a(out[j],a->block))goto fail_out;
  if(physical){aw32(out[j]+24,al4(out[j]+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(out[j],a->block);}
  if(checksum_a(out[j],a->block))goto fail_out;
 }
 goto done;
fail_out:memset(used,0,capacity);*new_root=0;*root_grew=0;rc=-1;
done:btree_path_release_a(a,nodes,depth);return rc;
}
typedef struct {ApfsTreeReader base;u8**nodes;const u64*refs;const u8*planned;size_t slots;u64 xid;int lower_same_xid;} CatalogPlanReader;
static int catalog_plan_read_ref_a(void*x,u64 ref,u8*out){
 CatalogPlanReader*r=x;if(!r||!out)return -1;
 for(size_t j=0;j<r->slots;j++)if(r->planned[j]&&r->refs[j]==ref){
  memcpy(out,r->nodes[j],r->base.a->block);
  if(r->lower_same_xid&&al8(out+16)==r->xid){if(r->xid<=1)return -1;aw64(out+16,r->xid-1);checksum_set_a(out,r->base.a->block);}
  return checksum_a(out,r->base.a->block);
 }
 return catalog_tree_ref_read_a(&r->base,ref,out);
}
/* Plan a composite catalog change over an evolving transaction-local B-tree.
 * Caller reserves worst-case COW slots per mutation; only final reachable
 * nodes are marked used. No disk writes or OMAP publication happen here. */
static int catalog_path_mutations_plan_a(Apfs*a,u64 root_ref,int physical,u64 omap_root,u64 xid,
 const ApfsCatalogMutation*mut,unsigned mutations,u8**out,u64*oids,u64*refs,u8*used,
 unsigned capacity,u64*new_root,int*root_grew){
 const unsigned stride=2*APFS_DEPTH+1;
 if(!a||!a->io||!root_ref||(!physical&&!omap_root)||!mut||!mutations||!out||!oids||!refs||!used||!new_root||!root_grew||
    xid<=a->xid||mutations>capacity/stride)return -1;
 size_t slots=(size_t)mutations*stride;memset(used,0,capacity);*new_root=0;*root_grew=0;
 u8*planned=a->io->alloc(a->io->context,slots);u8*reachable=a->io->alloc(a->io->context,slots);
 if(!planned||!reachable){if(planned)a->io->free(a->io->context,planned);if(reachable)a->io->free(a->io->context,reachable);return -1;}
 memset(planned,0,slots);memset(reachable,0,slots);
 for(size_t i=0;i<slots;i++){
  if(!out[i]||!oids[i]||oids[i]!=refs[i]||(physical?!physical_range_a(a,refs[i],1):refs[i]>APFS_ID_MASK)){
   goto fail;}
  for(size_t j=0;j<i;j++)if(out[i]==out[j]||oids[i]==oids[j]||refs[i]==refs[j]){
   goto fail;}
 }
 CatalogPlanReader reader={{a,omap_root,physical},out,refs,planned,slots,xid,1};
 u64 root=root_ref;int rc=-1;
 for(unsigned m=0;m<mutations;m++){
  const ApfsCatalogMutation*x=&mut[m];if(!x->key||x->key_len<8||x->op<APFS_CATALOG_INSERT||x->op>APFS_CATALOG_REMOVE)goto done;
  u64 kind=al8(x->key)>>60;
  if((kind==3&&x->key_len!=8)||(kind==8&&x->key_len!=16)||
     (kind==9&&(x->key_len<13||(al4(x->key+8)&1023u)!=x->key_len-12))||
     (kind==6&&(x->key_len!=8||(x->op!=APFS_CATALOG_REMOVE&&x->value_len!=4)))||
     (kind!=3&&kind!=6&&kind!=8&&kind!=9)||(x->op==APFS_CATALOG_REMOVE?(x->value||x->value_len):(!x->value||!x->value_len)))goto done;
  for(unsigned j=0;j<m;j++)if(!catalog_key_compare_a(mut[j].key,mut[j].key_len,x->key,x->key_len,NULL))goto done;
  u8*path[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned pathslots[APFS_DEPTH]={0},depth=0;
  if(btree_path_find_a(a,root,physical,0,0,0,x->key,x->key_len,catalog_key_compare_a,NULL,
      catalog_plan_read_ref_a,&reader,path,oldrefs,pathslots,APFS_DEPTH,&depth))goto done;
  unsigned off=m*stride;u64 next=0;int grew=0;
  if(btree_path_edit_split_a(a,(const u8*const*)path,oldrefs,pathslots,depth,0,0,0,xid,
      x->op==APFS_CATALOG_REMOVE,x->key,x->key_len,x->value,x->value_len,catalog_key_compare_a,NULL,
      out+off,oids+off,refs+off,planned+off,stride,&next,&grew)){
   btree_path_release_a(a,path,depth);goto done;
  }
  btree_path_release_a(a,path,depth);if(!next)goto done;root=next;*root_grew|=grew;
 }
 /* Route each candidate's minimum key from the final root. The view's XID
  * must include transaction-local nodes; same-XID nodes are not decremented. */
 {Apfs final_view=*a;final_view.xid=xid;reader.base.a=&final_view;reader.lower_same_xid=0;
  for(size_t j=0;j<slots;j++)if(planned[j]){
   ANode n;ARecord first;int isroot=!!(al2(out[j]+32)&1);
   if(node_fields_a(&final_view,out[j],&n,0,0,isroot,-1,7)||al4(out[j]+28)!=14||record_a(&n,0,&first))goto done;
   if(refs[j]==root){reachable[j]=1;continue;}if(isroot)continue;
   u8*path[APFS_DEPTH]={0};u64 pathrefs[APFS_DEPTH]={0};unsigned ps[APFS_DEPTH]={0},depth=0;
   int pr=btree_path_find_a(&final_view,root,physical,0,0,0,first.k,first.kn,catalog_key_compare_a,NULL,
       catalog_plan_read_ref_a,&reader,path,pathrefs,ps,APFS_DEPTH,&depth);int found=0;
   if(!pr)for(unsigned k=0;k<depth;k++)if(pathrefs[k]==refs[j])found=1;
   if(!pr)btree_path_release_a(&final_view,path,depth);else goto done;if(found)reachable[j]=1;
  }
 }
 {unsigned kept=0;for(size_t j=0;j<slots;j++)if(reachable[j]){
   if(oids[j]!=refs[j])goto done;
   if(physical){aw32(out[j]+24,al4(out[j]+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(out[j],a->block);if(checksum_a(out[j],a->block))goto done;}
   used[j]=1;kept++;
  }
  if(!kept)goto done;
  /* A COW of the tree changes where its root lives, not the tree's identity: as
   * long as the root does not split, the new root node keeps the tree's own
   * object id, so the parent volume's OMAP holds exactly one live record for it
   * and the superseded one can be retired instead of lingering as an
   * unreachable block that apfsck reports as a leaked omap record. When the
   * root splits there is a genuinely new node above the old one and it takes
   * the tree's id while the old root gets a fresh one. */
  if(!physical){
   int done_root=0;
   for(size_t j=0;j<slots;j++)if(used[j]&&refs[j]==root){
    if(done_root)goto done;
    oids[j]=root_ref;refs[j]=root_ref;
    /* The node was built with the fresh id the caller handed out; rewrite the
      * header so the published object carries the tree's own id, then reseal. */
    if(!physical){aw64(out[j]+8,root_ref);checksum_set_a(out[j],a->block);if(checksum_a(out[j],a->block))goto done;}
    done_root=1;
   }
   if(!done_root)goto done;
   *new_root=root_ref;rc=0;
  }else *new_root=root,rc=0;}
done:if(rc){memset(used,0,capacity);*new_root=0;*root_grew=0;}
 a->io->free(a->io->context,reachable);a->io->free(a->io->context,planned);return rc;
fail:a->io->free(a->io->context,reachable);a->io->free(a->io->context,planned);return -1;
}
/* Stage the final catalog COW nodes as one transaction unit. `target_blocks`
 * and object IDs are caller-reserved; OMAP mappings are returned for a later
 * batch publish. Failure restores both transaction entries and reservations. */
static int tx_stage_catalog_path_mutations_a(ApfsTx*t,u64 root_ref,int physical,u64 omap_root,u64 xid,
 const ApfsCatalogMutation*mut,unsigned mutations,u8**out,u64*oids,u64*refs,const u64*target_blocks,
 u8*used,unsigned capacity,ApfsOmapInsert*insert,unsigned insert_capacity,unsigned*insert_count,
 u64*new_root,int*root_grew){
 if(!t||!t->a||!target_blocks||!used||!insert_count||(!physical&&(!insert||insert_capacity<capacity))||t->attempted)return -1;
 unsigned initial=t->count,reserved=t->reserved_count;*insert_count=0;
 if(catalog_path_mutations_plan_a(t->a,root_ref,physical,omap_root,xid,mut,mutations,out,oids,refs,used,capacity,new_root,root_grew))return -1;
 int rc=-1;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  u8*b=out[j];u64 block=target_blocks[j];
  if(!block||!physical_range_a(t->a,block,1)||al8(b+8)!=oids[j]||al8(b+16)!=xid||al4(b+28)!=14||checksum_a(b,t->a->block))goto rollback;
  if(physical){if(block!=refs[j]||oids[j]!=refs[j])goto rollback;}
  else{if(oids[j]>APFS_ID_MASK||*insert_count>=insert_capacity)goto rollback;
   /* A logical tree is published through an object map, so its nodes must be
    * marked virtual: apfsck re-reads every node it reaches through an OMAP and
    * rejects any that still claims to be physical. Only touch the page when the
    * bit is actually set, so the checksum is not needlessly rewritten. */
   if(al4(b+24)&APFS_OBJECT_PHYSICAL){
    aw32(b+24,al4(b+24)&~APFS_OBJECT_PHYSICAL);checksum_set_a(b,t->a->block);if(checksum_a(b,t->a->block))goto rollback;}
  }
  for(unsigned k=0;k<t->count;k++)if(t->entry[k].block==block)goto rollback;
  if(tx_reserve_exact_a(t,block)||tx_stage_a(t,APFS_TX_METADATA,block,b))goto rollback;
  if(!physical)insert[(*insert_count)++]=(ApfsOmapInsert){oids[j],block};
 }
 if(!*new_root)goto rollback;rc=0;return rc;
rollback:
 for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved;*insert_count=0;*new_root=0;*root_grew=0;memset(used,0,capacity);return -1;
}
/* One transaction boundary from a composed catalog mutation set through the
 * volume OMAP, replacement APSB, container OMAP, CPM and NXSB publication.
 * File-data/Spaceman COW entries may already be staged in `t`; any later failure
 * aborts the whole transaction so callers cannot commit a mixed operation. */
static int tx_stage_catalog_checkpoint_update_a(ApfsTx*t,u64 catalog_root,int physical,u64 catalog_omap_root,u64 xid,
 const ApfsCatalogMutation*mut,unsigned mutation_count,u8**catalog_nodes,u64*catalog_oids,u64*catalog_refs,
 const u64*catalog_blocks,u8*catalog_used,unsigned catalog_capacity,ApfsOmapInsert*catalog_inserts,
 unsigned insert_capacity,unsigned*insert_count,u64*new_catalog_root,
 const u8*oldnx,const u8*old_container_omap,u64 old_container_root,const u8*old_volume,const u8*old_volume_omap,u64 old_volume_root,
 u64 new_volume_omap_paddr,u8**volume_node_out,u64*volume_node_oids,u64*volume_node_refs,u8*volume_node_used,unsigned volume_per_insert,
 const ApfsOmapInsert*container_inserts,unsigned container_insert_count,u64 new_container_omap_paddr,
 u8**container_node_out,u64*container_node_oids,u64*container_node_refs,u8*container_node_used,unsigned container_per_insert,
 u64 volume_superblock_paddr,u64 new_extref,u64 retire_cat_xid,const ApfsCheckpointPlan*plan,u64 desc_base,u32 desc_blocks,
 const ApfsCheckpointMapping*maps,unsigned map_count,u64 spaceman_oid,
 u64*new_volume_root,u64*new_container_root,int*container_root_grew){
 if(!t||!t->a||t->attempted||physical||!catalog_blocks||!catalog_nodes||!catalog_oids||!catalog_refs||!catalog_used||!catalog_inserts||!insert_count||
    !new_catalog_root||!volume_node_out||!volume_node_oids||!volume_node_refs||!volume_node_used||!volume_per_insert||
    !container_node_out||!container_node_oids||!container_node_refs||!container_node_used||!container_per_insert||
    !oldnx||!old_container_omap||!old_volume||!old_volume_omap||!plan||!maps||!map_count||!new_volume_root||!new_container_root||!container_root_grew||
    !catalog_capacity||insert_capacity<catalog_capacity||!catalog_omap_root||!mutation_count||!mut){
   return -1;}
 unsigned initial=t->count,reserved_initial=t->reserved_count,volume_slots=0;*insert_count=0;*new_catalog_root=0;
 if(tx_stage_catalog_path_mutations_a(t,catalog_root,0,catalog_omap_root,xid,mut,mutation_count,
       catalog_nodes,catalog_oids,catalog_refs,catalog_blocks,catalog_used,catalog_capacity,
       catalog_inserts,insert_capacity,insert_count,new_catalog_root,&(int){0}))goto abort;
 if(!*insert_count)goto abort;
 volume_slots=*insert_count;
 if((size_t)volume_slots>SIZE_MAX/volume_per_insert||(size_t)container_insert_count+2>SIZE_MAX/container_per_insert)goto abort;
 if(tx_stage_volume_checkpoint_update_a(t,oldnx,old_container_omap,old_container_root,old_volume,old_volume_omap,old_volume_root,
       catalog_inserts,*insert_count,new_volume_omap_paddr,volume_node_out,volume_node_oids,volume_node_refs,volume_node_used,volume_per_insert,
       container_inserts,container_insert_count,new_container_omap_paddr,container_node_out,container_node_oids,container_node_refs,
       container_node_used,container_per_insert,xid,volume_superblock_paddr,*new_catalog_root,new_extref,retire_cat_xid,plan,desc_base,desc_blocks,maps,map_count,
       spaceman_oid,new_volume_root,new_container_root,container_root_grew))goto abort;
 return 0;
abort:
 for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved_initial;t->attempted=1;*insert_count=0;*new_catalog_root=0;
 if(catalog_used)memset(catalog_used,0,catalog_capacity);
 if(volume_node_used&&volume_per_insert&&volume_slots<=SIZE_MAX/volume_per_insert)memset(volume_node_used,0,(size_t)volume_slots*volume_per_insert);
 if(container_node_used&&container_per_insert&&(size_t)container_insert_count+2<=SIZE_MAX/container_per_insert)
  memset(container_node_used,0,((size_t)container_insert_count+2)*container_per_insert);
 if(new_volume_root)*new_volume_root=0;if(new_container_root)*new_container_root=0;if(container_root_grew)*container_root_grew=0;
 return -1;
}
static int catalog_drec_path_edit_plan_a(Apfs*a,u64 root_ref,int physical,u64 omap_root,u64 xid,
 u64 parent,const char*name,u64 file_id,u64 date_added,unsigned type,int remove,
 u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*new_root,int*root_grew){
 if(!a)return -1;u8 key[1035],value[18];unsigned kn=0,vn=0;
 if(catalog_drec_key_a(a,parent,name,key,sizeof key,&kn)||(!remove&&catalog_drec_value_build_a(file_id,date_added,type,value,sizeof value,&vn)))return -1;
 return catalog_path_edit_plan_a(a,root_ref,physical,omap_root,xid,key,kn,remove?NULL:value,vn,remove,
    out,oids,refs,used,capacity,new_root,root_grew);
}
static int inode_path_stream_size_edit_plan_a(Apfs*a,u64 root_ref,int physical,u64 omap_root,u64 xid,
 u64 inode_id,u64 new_size,u64 allocated_size,u64 timestamp_ns,u8**out,u64*oids,u64*refs,u8*used,
 unsigned capacity,u64*new_root,int*root_grew){
 if(!a||!inode_id||inode_id>APFS_ID_MASK||!out||!oids||!refs||!used||!new_root||!root_grew||(!physical&&!omap_root))return -1;
 u8 key[8];aw64(key,inode_id|((u64)3<<60));ApfsTreeReader reader={a,omap_root,physical};
 u8*nodes[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;int rc=-1;
 if(btree_path_find_a(a,root_ref,physical,0,0,0,key,sizeof key,catalog_key_compare_a,NULL,catalog_tree_ref_read_a,&reader,
    nodes,oldrefs,slots,APFS_DEPTH,&depth))return -1;
 for(unsigned j=0;j<depth;j++)if(al4(nodes[j]+28)!=14||al8(nodes[j]+8)!=oldrefs[j])goto done;
 ANode leaf;if(node_fields_a(a,nodes[depth-1],&leaf,0,0,depth==1,0,7)||leaf.flags&4)goto done;
 ARecord found={0},record;int have=0;for(unsigned j=0;j<leaf.n;j++){
  if(record_a(&leaf,j,&record))goto done;if(record.kn==8&&al8(record.k)==al8(key)){if(have)goto done;found=record;have=1;}
 }
 if(!have)goto done;u8*value=a->io->alloc(a->io->context,found.vn);if(!value)goto done;
 if(inode_stream_size_edit_a(a,found.v,found.vn,value,found.vn,new_size,allocated_size,timestamp_ns)){a->io->free(a->io->context,value);goto done;}
 rc=btree_path_edit_split_a(a,(const u8*const*)nodes,oldrefs,slots,depth,0,0,0,xid,0,key,sizeof key,value,found.vn,
    catalog_key_compare_a,NULL,out,oids,refs,used,capacity,new_root,root_grew);
 a->io->free(a->io->context,value);if(rc)goto done;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  if(oids[j]!=refs[j]||al4(out[j]+28)!=14||checksum_a(out[j],a->block)){rc=-1;goto fail_out;}
  if(physical){aw32(out[j]+24,al4(out[j]+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(out[j],a->block);}
  if(checksum_a(out[j],a->block)){rc=-1;goto fail_out;}
 }
 goto done;
fail_out:memset(used,0,capacity);*new_root=0;*root_grew=0;
done:btree_path_release_a(a,nodes,depth);return rc;
}
static int inode_leaf_stream_size_edit_a(Apfs*a,const u8*old,u8*out,u64 new_oid,u64 xid,int root,
 u64 inode_id,u64 new_size,u64 allocated_size,u64 timestamp_ns){
 if(!a||!old||!out||!inode_id||inode_id>APFS_ID_MASK)return -1;ANode n;
 if(node_fields_a(a,(u8*)old,&n,0,0,root,0,7)||n.flags&4)return -1;u8 key[8];aw64(key,inode_id|((u64)3<<60));
 ARecord found={0},rec;int have=0;for(unsigned j=0;j<n.n;j++){if(record_a(&n,j,&rec))return -1;if(rec.kn==8&&al8(rec.k)==al8(key)){if(have)return -1;found=rec;have=1;}}
 if(!have)return -1;u8*value=a->io->alloc(a->io->context,found.vn);if(!value)return -1;int rc=-1;
 if(!inode_stream_size_edit_a(a,found.v,found.vn,value,found.vn,new_size,allocated_size,timestamp_ns))
  rc=btree_leaf_edit_a(a,old,out,new_oid,xid,root,0,0,0,0,key,sizeof key,value,found.vn,catalog_key_compare_a,NULL);
 a->io->free(a->io->context,value);return rc;
}
typedef struct {u64 parent,id;const char*name;ForeignEntry*out;int cap,skip,count,found;} DirQ;
static int directory_a(Apfs*a,const ARecord*r,void*arg){
 DirQ*q=arg;if(!key_a(r,q->parent,9))return 0;unsigned prefix=(a->features&9)?12:10;if(r->kn<prefix||r->vn<18)return -1;
 unsigned n=prefix==12?(al4(r->k+8)&1023):al2(r->k+8);if(n>r->kn-prefix||utf8_a(r->k+prefix,n))return -1;
 const char*name=(const char*)r->k+prefix;u64 id=al8(r->v);if(!id||id>APFS_ID_MASK)return -1;
 if(q->name){int same=same_a(a,name,q->name);if(same<0)return -1;if(!same)return 0;if(q->found)return -1;q->id=id;q->found=1;return 0;}
 if(q->skip){q->skip--;return 0;}if(q->count>=q->cap)return 1;
 /* Do not nest inode walks while a large directory walk retains its path.
  * Caller fills sizes with separate bounded lookups after collecting names. */
 ForeignEntry*e=q->out+q->count++;*e=(ForeignEntry){.size=id,.dir=(al2(r->v+16)&15)==4,.ro=1};strset(e->name,name,sizeof e->name);return q->count==q->cap?1:0;
}
typedef struct {u64 stream,at,end,physical;int found;} ExtentQ;
static int extent_a(Apfs*a,const ARecord*r,void*arg){
 ExtentQ*q=arg;if(!key_a(r,q->stream,8))return 0;if(r->kn!=16||r->vn!=24)return -1;
 u64 start=al8(r->k+8),length=al8(r->v)&0x00ffffffffffffffull,physical=al8(r->v+8);unsigned flags=al8(r->v)>>56;
 if(flags||al8(r->v+16)||!length||start%a->block||length%a->block||!arange(start,length,~(u64)0)||(physical&&!physical_range_a(a,physical,length/a->block)))return -1;
 if(q->at<start||q->at-start>=length)return 0;if(q->found)return -1;q->found=1;q->end=start+length;q->physical=physical?physical*a->block+(q->at-start):0;return 0;
}
typedef struct {u8 key[16],value[24];unsigned remove;} ApfsExtentEdit;
static int extent_record_build_a(Apfs*a,u64 stream,u64 logical,u64 length,u64 physical,u8 key[16],u8 value[24]){
 if(!a||!a->block||!stream||stream>APFS_ID_MASK||logical%a->block||!length||length%a->block||
    length>0x00ffffffffffffffull||logical>~(u64)0-length||!physical||!physical_range_a(a,physical,length/a->block))return -1;
 memset(value,0,24);aw64(key,stream|((u64)8<<60));aw64(key+8,logical);aw64(value,length);aw64(value+8,physical);return 0;
}
static int extent_overlay_plan_a(Apfs*a,u64 stream,const ARecord*old,unsigned old_count,
 u64 logical,u64 length,u64 physical,ApfsExtentEdit*out,unsigned capacity,unsigned*out_count){
 if(!a||!a->block||!stream||stream>APFS_ID_MASK||(!old&&old_count)||!out||!out_count||!capacity||!length||logical%a->block||length%a->block||
    length>0x00ffffffffffffffull||logical>~(u64)0-length||!physical||!physical_range_a(a,physical,length/a->block))return -1;
 u64 end=logical+length,prev_end=0;unsigned needed=1;int have_prev=0;
 for(unsigned i=0;i<old_count;i++){
  const ARecord*r=&old[i];if(!r->k||!r->v||r->kn!=16||r->vn!=24||!key_a(r,stream,8))return -1;
  u64 start=al8(r->k+8),bytes=al8(r->v)&0x00ffffffffffffffull,paddr=al8(r->v+8);
  if((al8(r->v)>>56)||al8(r->v+16)||!bytes||start%a->block||bytes%a->block||start>~(u64)0-bytes||
     !paddr||!physical_range_a(a,paddr,bytes/a->block)||(have_prev&&start<prev_end))return -1;
  u64 old_end=start+bytes;prev_end=old_end;have_prev=1;if(old_end<=logical||start>=end)continue;
  if(needed>~(unsigned)0-1-(start<logical)-(old_end>end))return -1;needed+=1+(start<logical)+(old_end>end);
 }
 if(needed>capacity)return -1;unsigned n=0;
 for(unsigned i=0;i<old_count;i++){
  const ARecord*r=&old[i];u64 start=al8(r->k+8),bytes=al8(r->v)&0x00ffffffffffffffull,paddr=al8(r->v+8),old_end=start+bytes;
  if(old_end<=logical||start>=end)continue;memset(&out[n],0,sizeof out[n]);memcpy(out[n].key,r->k,16);out[n++].remove=1;
  if(start<logical){if(extent_record_build_a(a,stream,start,logical-start,paddr,out[n].key,out[n].value))return -1;n++;}
  if(old_end>end){u64 right_phys=paddr+(end-start)/a->block;if(extent_record_build_a(a,stream,end,old_end-end,right_phys,out[n].key,out[n].value))return -1;n++;}
 }
 if(extent_record_build_a(a,stream,logical,length,physical,out[n].key,out[n].value))return -1;
 out[n++].remove=0;*out_count=n;return 0;
}
/* Apply one extent overlay's remove/insert sequence to a variable-key catalog
 * leaf and serialize its fresh COW version. Parent propagation/OMAP remain caller work. */
static int extent_leaf_overlay_edit_a(Apfs*a,const u8*old,u8*out,u64 new_oid,u64 xid,int root,
 u64 stream,const ApfsExtentEdit*edits,unsigned edit_count){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!old||!out||old==out||!stream||!edits||!edit_count||
    checksum_a(old,a->block)||!al8(old+8)||!al8(old+16)||xid<=al8(old+16)||al4(old+28)!=14||
    ((al4(old+24)&0xffffu)!=2&&(al4(old+24)&0xffffu)!=3))return -1;
 ANode node;if(node_fields_a(a,(u8*)old,&node,0,0,root,0,7)||node.flags&4||!node.n||edit_count>65535-node.n)return -1;
 size_t capacity=(size_t)node.n+edit_count;if(capacity>SIZE_MAX/sizeof(AWriteRecord))return -1;
 AWriteRecord*rows=a->io->alloc(a->io->context,capacity*sizeof *rows);if(!rows)return -1;int rc=-1;unsigned count=node.n;
 for(unsigned j=0;j<count;j++){
  ARecord r;if(record_a(&node,j,&r)||r.kn<8||!r.vn||
     (j&&catalog_key_compare_a(rows[j-1].k,rows[j-1].kn,r.k,r.kn,NULL)>=0))goto done;
  rows[j]=(AWriteRecord){r.k,r.v,r.kn,r.vn};
 }
 for(unsigned i=0;i<edit_count;i++){
  const ApfsExtentEdit*e=&edits[i];if(e->remove>1||!key_a(&(ARecord){.k=e->key,.kn=16},stream,8))goto done;
  int at=-1;unsigned pos=0;while(pos<count){int c=catalog_key_compare_a(rows[pos].k,rows[pos].kn,e->key,16,NULL);if(!c){at=(int)pos;break;}if(c>0)break;pos++;}
  if(e->remove){if(at<0)goto done;for(unsigned j=(unsigned)at;j+1<count;j++)rows[j]=rows[j+1];count--;continue;}
  u8 checkkey[16],checkval[24];u64 length=al8(e->value)&0x00ffffffffffffffull;
  if((al8(e->value)>>56)||al8(e->value+16)||extent_record_build_a(a,stream,al8(e->key+8),length,al8(e->value+8),checkkey,checkval)||memcmp(checkkey,e->key,16)||memcmp(checkval,e->value,24))goto done;
  if(at>=0)rows[at]=(AWriteRecord){e->key,e->value,16,24};
  else{if(count>=capacity)goto done;for(unsigned j=count;j>pos;j--)rows[j]=rows[j-1];rows[pos]=(AWriteRecord){e->key,e->value,16,24};count++;}
  for(unsigned j=1;j<count;j++)if(catalog_key_compare_a(rows[j-1].k,rows[j-1].kn,rows[j].k,rows[j].kn,NULL)>=0)goto done;
 }
 {u32 info=root?al4(old+a->block-40):0;u64 nodes=root?al8(old+a->block-8):1;
  rc=btree_node_build_a(out,a->block,new_oid,xid,al4(old+28),al4(old+24)&0xc0000000u,root,0,0,0,0,info,nodes,rows,count);}
done:a->io->free(a->io->context,rows);return rc;
}
static int fext_find_a(Apfs*,ExtentQ*);
static i64 stream_read_a(Apfs*a,u64 stream,u64 size,u64 off,void*p,size_t n){
 if(off>=size)return 0;n=MIN((u64)n,size-off);size_t done=0;
 while(done<n){ExtentQ q={.stream=stream,.at=off+done};if((a->sealed?fext_find_a(a,&q):walk_key_a(a,stream,8,extent_a,&q))||!q.found)return -1;
  size_t take=MIN((u64)(n-done),q.end-q.at);if(!take)return -1;
  if(!q.physical)memset((u8*)p+done,0,take);else if(abytes(a,q.physical,(u8*)p+done,take))return -1;done+=take;
 }return done;
}
typedef struct {u64 logical_start,length,physical,new_size,allocated_size;unsigned block_count;} ApfsFileCowPlan;
typedef struct {u64 stream,first,end,overlap,prev_end;const u64*blocks;unsigned count;int have_prev,bad;} FileCowCheck;
static int file_cow_extent_check_a(Apfs*a,const ARecord*r,void*arg){
 FileCowCheck*q=arg;if(!key_a(r,q->stream,8))return 0;if(r->kn!=16||r->vn!=24){q->bad=1;return -1;}
 u64 start=al8(r->k+8),length=al8(r->v)&0x00ffffffffffffffull,physical=al8(r->v+8),blocks=length/a->block;
 if((al8(r->v)>>56)||al8(r->v+16)||!physical||!length||start%a->block||length%a->block||
    start>~(u64)0-length||!physical_range_a(a,physical,blocks)||start!=(q->have_prev?q->prev_end:0)){q->bad=1;return -1;}
 u64 old_end=start+length;q->prev_end=old_end;q->have_prev=1;
 u64 lo=MAX(start,q->first),hi=MIN(old_end,q->end);if(hi>lo)q->overlap+=hi-lo;
 for(unsigned i=0;i<q->count;i++)if(q->blocks[i]>=physical&&q->blocks[i]-physical<blocks){q->bad=1;return -1;}
 return 0;
}
/* Stage a partial or extending write only to fresh contiguous blocks. Old bytes
 * are read before staging; holes in the old stream and overlapping allocations
 * are rejected so no uninitialized gap can become visible after publication. */
/* Convert a staged COW data plan into one coherent inode+extent+namespace
 * catalog batch. Existing extent removals/reinsertions with the same key are
 * normalized to a single replace before the multi-leaf B-tree planner runs. */
/* 1 when this inode value already carries the DSTREAM xfield (type 8), which
 * means the catalog already holds the APFS_TYPE_DSTREAM_ID record that names
 * it. Reads the xfield descriptor table in memory only -- no tree walk, so it
 * cannot change how many allocations a transaction makes. */
static int inode_has_stream_a(const u8*inode,unsigned len){
 if(!inode||len<96)return 0;
 unsigned count=al2(inode+92),used=al2(inode+94),at=4+(size_t)count*4;
 if(!count||len<92||at>len-92||used>(len-92)-at)return 0;
 unsigned end=at+used;
 for(unsigned j=0;j<count;j++){
  const u8*d=inode+96+j*4;unsigned size=al2(d+2);
  if(at>end||size>end-at)return 0;
  if(d[0]==8&&size==40)return 1;
  at+=(size+7)&~7u;
 }
 return 0;
}
static int catalog_file_write_mutations_a(Apfs*a,const AFile*f,const u8*old_inode,unsigned inode_len,
 const ARecord*old_extents,unsigned old_extent_count,const ApfsFileCowPlan*plan,u64 timestamp_ns,
 const ApfsCatalogMutation*namespace_mut,unsigned namespace_count,ApfsCatalogMutation*out,unsigned capacity,
 unsigned*out_count,u8*inode_key_out,u8*new_inode,unsigned new_inode_capacity,ApfsExtentEdit*edits,unsigned edit_capacity,
 int stream_is_new){
 if(!a||!a->block||!f||!old_inode||!inode_len||inode_len>new_inode_capacity||!plan||!out||!capacity||!out_count||!inode_key_out||!new_inode||
    !edits||!edit_capacity||(old_extent_count&&!old_extents)||(namespace_count&&!namespace_mut)||
    !f->id||!f->stream||!plan->length||!plan->block_count||plan->length!=(u64)plan->block_count*a->block||
    plan->logical_start%a->block||plan->physical==0||!physical_range_a(a,plan->physical,plan->block_count)||
    plan->allocated_size<plan->new_size||plan->allocated_size%a->block||!capacity||namespace_count>capacity-1)return -1;
 *out_count=0;
 if(inode_stream_size_edit_a(a,old_inode,inode_len,new_inode,inode_len,plan->new_size,plan->allocated_size,timestamp_ns))return -1;
 aw64(inode_key_out,f->id|((u64)3<<60));out[0]=(ApfsCatalogMutation){inode_key_out,new_inode,8,inode_len,APFS_CATALOG_REPLACE};unsigned count=1;
 unsigned edit_count=0;if(extent_overlay_plan_a(a,f->stream,old_extents,old_extent_count,plan->logical_start,plan->length,
       plan->physical,edits,edit_capacity,&edit_count))return -1;
 for(unsigned i=0;i<edit_count;i++){
  ApfsExtentEdit*e=&edits[i];unsigned at=count;
  for(unsigned j=1;j<count;j++)if(!catalog_key_compare_a(out[j].key,out[j].key_len,e->key,16,NULL)){at=j;break;}
  int exists=0;for(unsigned j=0;j<old_extent_count;j++)if(old_extents[j].kn==16&&!catalog_key_compare_a(old_extents[j].k,old_extents[j].kn,e->key,16,NULL)){exists=1;break;}
  if(at==count){if(count>=capacity-namespace_count)return -1;
   if(e->remove)out[count++]=(ApfsCatalogMutation){e->key,NULL,16,0,APFS_CATALOG_REMOVE};
   else out[count++]=(ApfsCatalogMutation){e->key,e->value,16,24,exists?APFS_CATALOG_REPLACE:APFS_CATALOG_INSERT};
  }else{
   ApfsCatalogMutation*m=&out[at];
   if(m->op==APFS_CATALOG_REMOVE&&!e->remove){m->value=e->value;m->value_len=24;m->op=APFS_CATALOG_REPLACE;}
   else if(m->op==APFS_CATALOG_INSERT&&e->remove){for(unsigned j=at;j+1<count;j++)out[j]=out[j+1];count--;}
   else if(m->op==APFS_CATALOG_REPLACE&&e->remove){m->value=NULL;m->value_len=0;m->op=APFS_CATALOG_REMOVE;}
   else if(m->op==APFS_CATALOG_REPLACE&&!e->remove){m->value=e->value;m->value_len=24;}
   else return -1;
  }
 }
 /* The catalog carries a second record per stream: APFS_TYPE_DSTREAM_ID names
  * the stream and counts the references to it. apfsck builds its dstream table
  * from that record alone (parse_dstream_id_record), so a file whose inode gained
  * a DSTREAM xfield is invisible to it -- and its extents then look orphaned --
  * until the matching record exists. */
 /* The record is staged only when the catalog does not have it yet: a second
  * write to the same file finds it already there, and inserting a duplicate key
  * is not a write the catalog planner can perform. Nothing about the stream
  * changed, so the existing record is left exactly as it is. */
 /* Staged only when this write is what gives the file a stream. A second write
  * finds the inode already carrying its DSTREAM xfield, and with it the record
  * this one would duplicate -- inserting a duplicate key is not a write the
  * catalog planner can perform. The caller knows which case it is because it
  * built the inode, so nothing is read here to find out. */
 if(stream_is_new){
  if(count>=capacity-namespace_count)return -1;
  {u8*dkey=inode_key_out+8,*dval=inode_key_out+16;
   aw64(dkey,f->stream|((u64)6<<60));aw32(dval,1);
   out[count++]=(ApfsCatalogMutation){dkey,dval,8,4,APFS_CATALOG_INSERT};}}
 if(count>capacity-namespace_count)return -1;
 for(unsigned j=0;j<namespace_count;j++)out[count++]=namespace_mut[j];
 for(unsigned i=0;i<count;i++)for(unsigned j=0;j<i;j++)
  if(!catalog_key_compare_a(out[i].key,out[i].key_len,out[j].key,out[j].key_len,NULL))return -1;
 *out_count=count;return 0;
}
static int tx_stage_file_data_cow_a(ApfsTx*t,const AFile*f,u64 offset,const void*input,size_t length,
 u64 new_size,u64 old_allocated_size,const u64*new_blocks,unsigned supplied,ApfsFileCowPlan*out){
 if(!t||!t->a||!t->a->block||!t->a->io||!t->a->io->alloc||!t->a->io->free||!t->a->io->read||!t->entry||!t->reserved||t->attempted||!f||!input||!length||!new_blocks||!out||!f->stream||
    f->dir||f->special||f->symlink||f->resource||f->bsd||
    (f->flags&APFS_INODE_REFUSED_FLAGS)||
    (f->mode&0170000)!=0100000||t->a->sealed||t->a->fusion||new_size<f->size||
    offset>~(u64)0-length||new_size<offset+length||old_allocated_size<f->size||old_allocated_size%t->a->block||
    t->count>t->capacity||t->reserved_count>t->reserved_capacity){return -1;}
 *out=(ApfsFileCowPlan){0};unsigned reserved_initial=t->reserved_count;
 u64 block=t->a->block,first_byte=MIN(offset,f->size),first=first_byte/block,end_byte=MAX(new_size,offset+length);
 u64 end=end_byte/block+(end_byte%block!=0);if(end<=first||end-first>~(u32)0||end>~(u64)0/block)return -1;unsigned needed=(unsigned)(end-first);
 if(needed!=supplied||needed>t->capacity-t->count||needed>SIZE_MAX/block||new_blocks[0]>~(u64)0-(needed-1)||
    !physical_range_a(t->a,new_blocks[0],needed))return -1;
 for(unsigned i=0;i<needed;i++){
  if(!physical_range_a(t->a,new_blocks[i],1)||(i&&new_blocks[i]!=new_blocks[0]+i))return -1;
  for(unsigned j=0;j<i;j++)if(new_blocks[i]==new_blocks[j])return -1;
  for(unsigned j=0;j<t->count;j++)if(t->entry[j].block==new_blocks[i])return -1;
 }
 FileCowCheck check={.stream=f->stream,.first=first*block,.end=end*block,.blocks=new_blocks,.count=needed};
 {int wr=walk_key_a(t->a,f->stream,8,file_cow_extent_check_a,&check);
  if(wr||check.bad||check.overlap>old_allocated_size||
     (f->size&&(!check.have_prev||check.prev_end<(f->size/block+(f->size%block!=0))*block)))return -1;}
 if(0)if(0||check.bad||check.overlap>old_allocated_size||
    (f->size&&(!check.have_prev||check.prev_end<(f->size/block+(f->size%block!=0))*block))){
   return -1;}
 u64 cow_bytes=(u64)needed*block;if(old_allocated_size-check.overlap>~(u64)0-cow_bytes)return -1;
 size_t scratch_bytes=(size_t)needed*block;u8*scratch=t->a->io->alloc(t->a->io->context,scratch_bytes);if(!scratch)return -1;
 u64 write_end=offset+length;int rc=-1;
 for(unsigned i=0;i<needed;i++){
  u64 logical=(first+i)*block;u8*page=scratch+(size_t)i*block;memset(page,0,block);
  size_t preserve=logical<f->size?(size_t)MIN(block,f->size-logical):0;
  if(preserve&&stream_read_a(t->a,f->stream,f->size,logical,page,preserve)!=(i64)preserve)goto done;
  u64 lo=MAX(logical,offset),hi=MIN(logical+block,write_end);
  if(hi>lo)memcpy(page+(lo-logical),(const u8*)input+(lo-offset),hi-lo);
 }
 for(unsigned i=0;i<needed;i++)if(tx_reserve_exact_a(t,new_blocks[i])){t->reserved_count=reserved_initial;goto done;}
 {unsigned initial=t->count;for(unsigned i=0;i<needed;i++)if(tx_stage_a(t,APFS_TX_FILE_DATA,new_blocks[i],scratch+(size_t)i*block)){
   for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);t->count=initial;t->reserved_count=reserved_initial;goto done;
  }
 }
 *out=(ApfsFileCowPlan){.logical_start=first*block,.length=cow_bytes,.physical=new_blocks[0],.new_size=new_size,
  .allocated_size=old_allocated_size-check.overlap+cow_bytes,.block_count=needed};rc=0;
done:t->a->io->free(t->a->io->context,scratch);return rc;
}
/* Complete write operation inputs: caller preselects/reserves COW object IDs and
 * physical slots; this coordinator stages data, composes inode+extent+namespace
 * records, then publishes the catalog and both OMAP/checkpoint layers in `tx`. */
typedef struct {
 u64 catalog_root,catalog_omap_root;u8**catalog_nodes;u64*catalog_oids,*catalog_refs,*catalog_blocks;u8*catalog_used;
 unsigned catalog_capacity;ApfsOmapInsert*catalog_inserts;unsigned catalog_insert_capacity;
 const u8*nx,*container_omap,*volume,*volume_omap;u64 container_root,volume_root,new_volume_omap_paddr;
 u8**volume_nodes;u64*volume_oids,*volume_refs;u8*volume_used;unsigned volume_per_insert;
 const ApfsOmapInsert*container_inserts;unsigned container_insert_count;u64 new_container_omap_paddr;
 u8**container_nodes;u64*container_oids,*container_refs;u8*container_used;unsigned container_per_insert;
 u64 volume_superblock_paddr;u64 new_extref;u64 retire_cat_xid;const ApfsCheckpointPlan*checkpoint;u64 desc_base;u32 desc_blocks;
 const ApfsCheckpointMapping*maps;unsigned map_count;u64 spaceman_oid;
} ApfsFileWriteCommit;
static int tx_stage_file_write_commit_a(ApfsTx*t,const AFile*f,u64 offset,const void*input,size_t length,
 u64 new_size,u64 old_allocated_size,const u64*new_data_blocks,unsigned data_block_count,
 const u8*old_inode,unsigned inode_len,const ARecord*old_extents,unsigned old_extent_count,u64 timestamp_ns,u64 xid,
 const ApfsCatalogMutation*namespace_mut,unsigned namespace_count,const ApfsFileWriteCommit*c,
 ApfsFileCowPlan*plan_out,u64*new_catalog_root,u64*new_volume_root,u64*new_container_root,int*container_root_grew){
 if(!plan_out||!new_catalog_root||!new_volume_root||!new_container_root||!container_root_grew)return -1;
 *plan_out=(ApfsFileCowPlan){0};*new_catalog_root=*new_volume_root=*new_container_root=0;*container_root_grew=0;
 if(!t||!t->a||!c||!f||!old_inode||!inode_len||(old_extent_count&&!old_extents)||(namespace_count&&!namespace_mut)||
    xid<=t->a->xid||old_extent_count>(SIZE_MAX/sizeof(ApfsExtentEdit)-1)/3)return -1;
 size_t edit_capacity=(size_t)old_extent_count*3+1;
 if(edit_capacity>SIZE_MAX/sizeof(ApfsExtentEdit)||edit_capacity>SIZE_MAX/sizeof(ApfsCatalogMutation)-1||
    namespace_count>SIZE_MAX/sizeof(ApfsCatalogMutation)-edit_capacity-1)return -1;
 size_t mutation_capacity=edit_capacity+1+namespace_count;
 if(mutation_capacity>(size_t)~0u)return -1;
 ForeignIo*io=t->a->io;if(!io||!io->alloc||!io->free)return -1;
 ApfsExtentEdit*edits=io->alloc(io->context,edit_capacity*sizeof *edits);
 ApfsCatalogMutation*mut=io->alloc(io->context,mutation_capacity*sizeof *mut);
 /* The DSTREAM record this batch appends needs its own key and value bytes;
  * they ride in the same allocation as the inode key so one free covers both. */
 enum {FILE_KEY_TAIL=12};
 u8*inode_key=io->alloc(io->context,8+FILE_KEY_TAIL),*new_inode=io->alloc(io->context,inode_len);
 if(!edits||!mut||!inode_key||!new_inode){if(edits)io->free(io->context,edits);if(mut)io->free(io->context,mut);
  if(inode_key)io->free(io->context,inode_key);if(new_inode)io->free(io->context,new_inode);return -1;}
 unsigned initial=t->count,reserved_initial=t->reserved_count,out_count=0,insert_count=0;ApfsFileCowPlan plan;int rc=-1;
 if(tx_stage_file_data_cow_a(t,f,offset,input,length,new_size,old_allocated_size,new_data_blocks,data_block_count,&plan))goto done;
 if(catalog_file_write_mutations_a(t->a,f,old_inode,inode_len,old_extents,old_extent_count,&plan,timestamp_ns,
      namespace_mut,namespace_count,mut,(unsigned)mutation_capacity,&out_count,inode_key,new_inode,inode_len,edits,(unsigned)edit_capacity,
      !inode_has_stream_a(old_inode,inode_len)))goto abort;
 if(tx_stage_catalog_checkpoint_update_a(t,c->catalog_root,0,c->catalog_omap_root,xid,mut,out_count,
      c->catalog_nodes,c->catalog_oids,c->catalog_refs,c->catalog_blocks,c->catalog_used,c->catalog_capacity,
      c->catalog_inserts,c->catalog_insert_capacity,&insert_count,new_catalog_root,c->nx,c->container_omap,c->container_root,
      c->volume,c->volume_omap,c->volume_root,c->new_volume_omap_paddr,c->volume_nodes,c->volume_oids,c->volume_refs,c->volume_used,
      c->volume_per_insert,c->container_inserts,c->container_insert_count,c->new_container_omap_paddr,c->container_nodes,
      c->container_oids,c->container_refs,c->container_used,c->container_per_insert,c->volume_superblock_paddr,
      c->new_extref,c->retire_cat_xid,c->checkpoint,
      c->desc_base,c->desc_blocks,c->maps,c->map_count,c->spaceman_oid,new_volume_root,new_container_root,container_root_grew))goto abort;
 *plan_out=plan;rc=0;goto done;
abort:
 for(unsigned j=initial;j<t->count;j++)if(t->entry[j].data)io->free(io->context,t->entry[j].data);
 t->count=initial;t->reserved_count=reserved_initial;t->attempted=1;*new_catalog_root=*new_volume_root=*new_container_root=0;*container_root_grew=0;
done:io->free(io->context,edits);io->free(io->context,mut);io->free(io->context,inode_key);io->free(io->context,new_inode);return rc;
}
typedef struct {u64 id,stream,size,off;const char*name;void*out;size_t n;int found,external;} XattrQ;
static int xattr_visit_a(Apfs*a,const ARecord*r,void*arg){
 (void)a;XattrQ*q=arg;if(!key_a(r,q->id,4))return 0;
 if(r->kn<11||r->vn<4)return -1;unsigned chars=al2(r->k+8);
 if(!chars||chars>r->kn-10||r->k[10+chars-1]||strlen((const char*)r->k+10)!=chars-1)return -1;
 if(!eq((const char*)r->k+10,q->name))return 0;if(q->found++)return -1;
 unsigned flags=al2(r->v),len=al2(r->v+2);if((flags&~31u)||len>r->vn-4||(flags&3)==0||(flags&3)==3)return -1;
 if(flags&1){if(len!=48||al8(r->v+28))return -1;q->external=1;q->stream=al8(r->v+4);q->size=al8(r->v+12);if(!q->stream)return -1;}
 else{q->size=len;if(q->out&&q->off<len){q->n=MIN(q->n,len-q->off);memcpy(q->out,r->v+4+q->off,q->n);}else q->n=0;}
 return 0;
}
static i64 xattr_read_a(Apfs*a,u64 id,const char*name,u64 off,void*out,size_t n,u64*size){
 XattrQ q={.id=id,.name=name,.off=off,.out=out,.n=n};if(walk_key_a(a,id,4,xattr_visit_a,&q)||!q.found)return -1;
 if(size)*size=q.size;if(!out)return 0;if(off>=q.size)return 0;
 return q.external?stream_read_a(a,q.stream,q.size,off,out,MIN((u64)n,q.size-off)):(i64)q.n;
}
typedef struct {Apfs*a;AFile*f;} ACompressed;
static i64 compressed_attr_a(void*x,u64 off,void*out,size_t n,u64*size){ACompressed*c=x;return xattr_read_a(c->a,c->f->id,"com.apple.decmpfs",off,out,n,size);}
static i64 compressed_resource_a(void*x,u64 off,void*out,size_t n,u64*size){ACompressed*c=x;return xattr_read_a(c->a,c->f->id,"com.apple.ResourceFork",off,out,n,size);}
static AppleCompressed compression_a(ACompressed*c){return (AppleCompressed){c,compressed_attr_a,compressed_resource_a};}
static int compressed_size_a(Apfs*a,AFile*f){ACompressed context={a,f};AppleCompressed c=compression_a(&context);u32 type;u64 size;
 if(apple_compressed_info(&c,&type,&size)||((f->flags&0x40000)&&f->size!=size))return -1;f->size=size;return 0;
}
#include "apfs_advanced.h"
/* Real UTF-8 volume names (APSB has 256 bytes) with unambiguous stable
 * aliases. Old /Volume N paths stay valid; duplicate/reserved names use aliases. */
static int alias_slot_a(const char*name){
 const char*prefix="Volume ";for(unsigned j=0;prefix[j];j++)if(*name++!=prefix[j])return -1;
 unsigned n=0,digits=0;while(*name>='0'&&*name<='9'){if(++digits>3||(!n&&*name=='0'))return -1;n=n*10+(*name++-'0');}
 return !*name&&digits&&n&&n<=APFS_VOLUMES?(int)n-1:-1;
}
static int raw_label_a(Apfs*a,unsigned slot,char label[256]){
 u64 physical;if(slot>=APFS_VOLUMES||!a->fs_oid[slot]||map_a(a,a->container_omap,a->fs_oid[slot],&physical))return -1;
 u8*b=a->io->alloc(a->io->context,a->block);if(!b)return -1;int result=-1;
 if(!object_a(a,physical,b,13)&&al8(b+8)==a->fs_oid[slot]&&!memcmp(b+32,"APSB",4)){
  unsigned n=0;while(n<256&&b[704+n])n++;
  if(n&&n<256&&!utf8_a(b+704,n+1)){memcpy(label,b+704,n+1);result=0;}
 }a->io->free(a->io->context,b);return result;
}
static void volume_label_a(Apfs*a,unsigned slot,char label[256]){
 char num[24],actual[256];number(num,slot+1);strset(label,"Volume ",256);append(label,num,256);
 if(raw_label_a(a,slot,actual)||alias_slot_a(actual)>=0)return;
 for(unsigned j=0;j<APFS_VOLUMES;j++)if(j!=slot&&a->fs_oid[j]){char other[256];if(!raw_label_a(a,j,other)&&eq(actual,other))return;}
 strset(label,actual,256);
}
static int path_a(Apfs*a,const char*path,const char**inner,int*slot){
 if(!path||*path!='/')return -1;while(*path=='/')path++;if(!*path){*slot=-1;*inner="/";return 0;}
 char name[256];unsigned n=0;while(*path&&*path!='/'){if(n>=sizeof name-1)return -1;name[n++]=*path++;}name[n]=0;
 int index=alias_slot_a(name);
 if(index<0){for(unsigned j=0;j<APFS_VOLUMES;j++)if(a->fs_oid[j]){char label[256];volume_label_a(a,j,label);if(eq(name,label)){index=j;break;}}}
 if(index<0||!a->fs_oid[index])return -1;*slot=index;*inner=*path?path:"/";if(volume_a(a,index))return -1;return snapshot_path_a(a,inner);
}
static int resolve_a(Apfs*a,const char*path,AFile*f){
 if(!path||*path!='/')return -1;char*owned=NULL;int result=-1;unsigned links=0;
restart:
 if(inode_a(a,2,f)||!f->dir)goto done;const char*base=path;
 while(*path){while(*path=='/')path++;if(!*path)break;
  if(!f->dir&&eq(path,"..namedfork/rsrc")){u64 size;if(xattr_read_a(a,f->id,"com.apple.ResourceFork",0,NULL,0,&size))goto done;f->resource=1;f->size=size;f->special=0;f->bsd&=~0x20u;result=0;goto done;}
  if(!f->dir)goto done;
  const char*component=path;char name[1021];unsigned n=0;
  while(*path&&*path!='/'){if(n>=sizeof name-1)goto done;name[n++]=*path++;}name[n]=0;if(eq(name,".")||eq(name,".."))goto done;
  DirQ q={.parent=f->id,.name=name};if(walk_key_a(a,f->id,9,directory_a,&q)||!q.found||inode_a(a,q.id,f))goto done;
  if(f->bsd&0x800000u){
   if(++links>40)goto done;char*next=firm_path_a(a,f,path);if(!next)goto done;
   if(owned)a->io->free(a->io->context,owned);owned=next;path=owned;goto restart;
  }
  if(f->symlink){
   u64 size;if(++links>40||xattr_read_a(a,f->id,"com.apple.fs.symlink",0,NULL,0,&size)||!size||size>~(size_t)0-1)goto done;
   char*target=a->io->alloc(a->io->context,size+1);if(!target)goto done;
   if(xattr_read_a(a,f->id,"com.apple.fs.symlink",0,target,size,NULL)!=(i64)size){a->io->free(a->io->context,target);goto done;}target[size]=0;
   char*next=foreign_link_path(a->io,base,component-base,target,size,path);a->io->free(a->io->context,target);if(!next)goto done;
   if(owned)a->io->free(a->io->context,owned);owned=next;path=owned;goto restart;
  }
 }result=0;
done:if(owned)a->io->free(a->io->context,owned);return result;
}
int apfs_volume_stat(ForeignIo*i,const char*path,ForeignEntry*out){
 if(!out)return -1;Apfs a;if(container_a(&a,i))return -1;const char*inner;int slot;
 if(path_a(&a,path,&inner,&slot))return -1;if(slot<0){*out=(ForeignEntry){.dir=1,.ro=1};return 0;}
 if(a.snapshot_catalog){*out=(ForeignEntry){.dir=1,.ro=1};return 0;}
 AFile f;if(resolve_a(&a,inner,&f))return -1;*out=(ForeignEntry){.size=f.size,.dir=f.dir,.ro=1};return 0;
}
int apfs_volume_list(ForeignIo*i,const char*path,ForeignEntry*out,int cap,int skip){
 if(cap<0||skip<0||(!out&&cap))return -1;Apfs a;if(container_a(&a,i))return -1;const char*inner;int slot;
 if(path_a(&a,path,&inner,&slot))return -1;
 if(slot<0){int n=0;for(unsigned j=0;j<APFS_VOLUMES&&n<cap;j++)if(a.fs_oid[j]){if(skip){skip--;continue;}out[n]=(ForeignEntry){.dir=1,.ro=1};char label[256];volume_label_a(&a,j,label);strset(out[n++].name,label,sizeof out[0].name);}return n;}
 if(a.snapshot_catalog)return snapshot_list_a(&a,out,cap,skip);
 AFile f;if(resolve_a(&a,inner,&f)||!f.dir)return -1;DirQ q={.parent=f.id,.out=out,.cap=cap,.skip=skip};
 if(cap&&walk_key_a(&a,f.id,9,directory_a,&q)<0)return -1;
 for(int j=0;j<q.count;j++){u64 id=out[j].size;if(inode_a(&a,id,&f))return -1;out[j].size=f.size;out[j].dir=f.dir;}return q.count;
}
i64 apfs_volume_read(ForeignIo*i,const char*path,u64 off,void*p,size_t n){
 if(n&&!p)return -1;Apfs a;if(container_a(&a,i))return -1;const char*inner;int slot;
 if(path_a(&a,path,&inner,&slot)||slot<0||a.snapshot_catalog)return -1;AFile f;if(resolve_a(&a,inner,&f)||f.dir||f.special)return -1;
 if(f.resource)return xattr_read_a(&a,f.id,"com.apple.ResourceFork",off,p,n,NULL);
 if(f.bsd&0x20){ACompressed context={&a,&f};AppleCompressed c=compression_a(&context);return apple_compressed_read(&c,off,p,n);}
 return stream_read_a(&a,f.stream,f.size,off,p,n);
}

/* Deliberately conservative preflight for the eventual APFS transaction
 * writer. This is an inspection-only allowlist: it never calls write/flush.
 * Unknown catalog record kinds and xfields fail closed. */
static int writable_record_a(Apfs*a,const ARecord*r,void*arg){
 (void)arg;if(r->kn<8)return -1;u64 key=al8(r->k),oid=key&APFS_ID_MASK;unsigned type=key>>60;
 if(!oid)return -1;
 if(type==3){
  if(r->kn!=8||r->vn<92)return -1;const u8*v=r->v;unsigned mode=al2(v+80)&0170000;
  /* mkapfs (and Apple's formatter) always set NO_RSRC_FORK; it means "there is
   * no resource fork to keep in sync", not "do not write". Reject only the
   * flags this profile cannot honour: compression, hardlink-private state,
   * sparse/data-dependent inodes, purgeable/sync-root bookkeeping, or any
   * unknown bit outside the documented set. */
  if((mode!=0100000&&mode!=0040000)||(al8(v+48)&~APFS_PREFLIGHT_INODE_FLAGS)||al4(v+68))return -1;
  if(r->vn==92)return 0;
  unsigned bytes=r->vn-92;if(bytes<4)return -1;unsigned count=al2(v+92),used=al2(v+94),at=4+count*4;
  if(at>bytes||used>bytes-at)return -1;unsigned end=at+used;unsigned name_seen=0;
  /* Every real APFS v2 volume names its inodes: the primary name xfield (type 4,
   * flags DO_NOT_COPY) is as mandatory as the fixed data stream (type 8). Both
   * are admitted here; every other xfield still fails closed. */
  for(unsigned j=0;j<count;j++){
   const u8*d=v+96+j*4;unsigned size=al2(d+2),type=d[0],flags=d[1];
   if(at>end||!size||size>end-at)return -1;
   /* `at` is relative to the xfield blob that starts at v+92, not to v. */
   if(type==8){if(size!=40||flags!=0x20||al8(v+92+at+16))return -1;}
   else if(type==4){
    if(name_seen++||flags!=0x02)return -1;const u8*n=v+92+at;
    if(n[size-1]||!n[0])return -1;
    for(unsigned k=0;k+1<size;k++)if(!n[k])return -1;
   }
   else return -1;
   at+=(size+7)&~7u;if(at>end)return -1;
  }
  if(at!=end)return -1;return 0;
 }
 if(type==9){
  unsigned prefix=(a->features&9)?12:10;if(r->kn<prefix||r->vn<18)return -1;
  unsigned n=prefix==12?(al4(r->k+8)&1023):al2(r->k+8);
  if(!n||n>r->kn-prefix||utf8_a(r->k+prefix,n)||!al8(r->v))return -1;
  unsigned kind=al2(r->v+16)&15;if(kind!=4&&kind!=8)return -1;return 0;
 }
 if(type==8){
  if(r->kn!=16||r->vn!=24)return -1;u64 length=al8(r->v)&0x00ffffffffffffffull,physical=al8(r->v+8);
  if((al8(r->v)>>56)||al8(r->v+16)||!length||!physical||length%a->block||!arange(physical,length/a->block,a->blocks))return -1;
  return 0;
 }
 if(type==6){
  /* struct apfs_dstream_id_val holds a single __le32 reference count, keyed by
   * struct apfs_dstream_id_key (a bare 8-byte key header) -- apfs/raw.h. The
   * composer writes exactly this record for every stream it gives an inode (see
   * tx_stage_inode_records_a), and apfsck builds its dstream table from it, so a
   * profile that refused it could never rewrite a volume it had written itself.
   * The count is the number of inodes naming the stream; zero would describe a
   * stream nothing claims. */
  if(r->kn!=8||r->vn!=4)return -1;return al4(r->v)?0:-1;
 }
 /* Xattrs (including compression/resource forks), snapshots, hard-link and
  * unknown records are intentionally unsupported in this first profile. */
 return -1;
}
static int zero_uuid_a(const u8*p){u8 v=0;for(unsigned j=0;j<16;j++)v|=p[j];return !v;}

int apfs_volume_write_preflight(ForeignIo*i,const char*path){
 if(!i||!i->write||!i->flush||i->logical_bytes!=512||!path)return FOREIGN_READ_ONLY;
 Apfs a;if(container_a(&a,i))return FOREIGN_IO;const char*inner;int slot;
 if(path_a(&a,path,&inner,&slot)||slot<0)return FOREIGN_INVALID;
 while(*inner=='/')inner++;if(*inner)return FOREIGN_INVALID;
 unsigned volumes=0;for(unsigned j=0;j<APFS_VOLUMES;j++)volumes+=!!a.fs_oid[j];
 /* Require the simplest inspectable geometry. This success is NOT write
  * authorization; CRUD dispatch remains disabled until independent gates. */
 if(volumes!=1||a.fusion||a.sealed||a.role||!zero_uuid_a(a.group)||
    (a.features&~APFS_PREFLIGHT_FEATURES)||a.snapshot_catalog)return FOREIGN_READ_ONLY;
 if(walk_all_a(&a,writable_record_a,NULL))return FOREIGN_READ_ONLY;
 return FOREIGN_OK;
}

/* Attach preflight: a container signature alone isn't a browsable volume. */
int apfs_volume_validate(ForeignIo*i){
 Apfs a;if(container_a(&a,i))return -1;
 for(unsigned j=0;j<APFS_VOLUMES;j++)if(a.fs_oid[j]&&!volume_a(&a,j)){
  AFile root;if(!inode_a(&a,2,&root)&&root.dir)return 0;
 }return -1;
}

/* Identity only: this helper does NOT authenticate an anchor. The Image4
 * adapter calls it only after the complete frozen container has matched an
 * Apple-signed caos digest, and separately matches casy before the audit. */
int apfs_volume_seal_identity(ForeignIo*io,const char*path,ApfsSealAnchor*out){
 if(!out)return -1;memset(out,0,sizeof *out);Apfs a;const char*inner;int slot;
 if(container_a(&a,io)||path_a(&a,path,&inner,&slot)||slot<0||a.snapshot_catalog)return -1;
 while(*inner=='/')inner++;if(*inner||!a.sealed)return -1;
 ApfsSealAnchor anchor={.snapshot_xid=a.snapshot_xid,.hash_type=a.hash_type,.hash_size=a.hash_size};
 memcpy(anchor.volume_uuid,a.uuid,16);memcpy(anchor.root_hash,a.root_hash,a.hash_size);*out=anchor;return 0;
}

#include "apfs_seal.h"

/* The public mutators last: they use the APFS_OP_* scale and the composer that
 * apfs_compose.h defines. */
#include "apfs_compose.h"
#include "apfs_ops.h"
