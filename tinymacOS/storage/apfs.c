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
#define APFS_OBJECT_PHYSICAL 0x40000000u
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
static int btree_node_build_a(u8*b,unsigned block,u64 oid,u64 xid,unsigned subtype,
 int root,unsigned level,int fixed,unsigned keysize,unsigned valsize,u32 info_flags,
 u64 node_count,const AWriteRecord*items,unsigned count){
 if(!b||block<4096||block>65536||(block&(block-1))||!oid||!xid||level>=APFS_DEPTH||!items||!count||count>65535)return -1;
 unsigned stride=fixed?4:8,toc=56,tocbytes;
 if(count>65535/stride)return -1;tocbytes=count*stride;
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
 memset(b,0,block);aw64(b+8,oid);aw64(b+16,xid);aw32(b+24,root?2:3);aw32(b+28,subtype);
 u16 flags=(root?1:0)|(level==0?2:0)|(fixed?4:0);aw16(b+32,flags);aw16(b+34,level);aw32(b+36,count);aw16(b+40,0);aw16(b+42,tocbytes);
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
 result=btree_node_build_a(out,a->block,oid,xid,subtype,root,0,fixed,keysize,valsize,info,nodes,rows,n.n);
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
  u32 subtype=al4(old+28);if(btree_node_build_a(lt,a->block,leftoid,xid,subtype,0,0,fixed,keysize,valsize,0,1,rows,split)||
     btree_node_build_a(rt,a->block,rightoid,xid,subtype,0,0,fixed,keysize,valsize,0,1,rows+split,count-split))goto split_done;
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
  u32 info=al4(old+a->block-40);if(btree_node_build_a(rtop,a->block,rootoid,xid,al4(old+28),1,1,fixed,keysize,valsize,info,oldnodes+2,rows,2))goto root_split_done;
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
  if(need<=limit){u32 info=root?al4(old+a->block-40):0;u64 nodes=root?al8(old+a->block-8)+(add_right?1:0):1;
   if(root&&(!al8(old+a->block-8)||nodes<al8(old+a->block-8)))goto internal_done;
   if(btree_node_build_a(lt,a->block,leftoid,xid,subtype,root,n.level,fixed,keysize,valsize,info,nodes,rows,cap))goto internal_done;
   memcpy(leftout,lt,a->block);*split_out=0;result=0;
  }else{
   if(!rightout||cap<2||leftoid==rightoid)goto internal_done;
   u64 total=0,prefix=0,best=~(u64)0;unsigned cut=0;
   for(unsigned j=0;j<cap;j++)total+=rows[j].kn+rows[j].vn;
   for(unsigned j=1;j<cap;j++){prefix+=rows[j-1].kn+rows[j-1].vn;u64 lneed=56+(u64)j*stride+prefix,rneed=56+(u64)(cap-j)*stride+(total-prefix);
    if(lneed>a->block||rneed>a->block)continue;u64 d=prefix>(total-prefix)?prefix-(total-prefix):(total-prefix)-prefix;if(d<best){best=d;cut=j;}}
   if(!cut||btree_node_build_a(lt,a->block,leftoid,xid,subtype,0,n.level,fixed,keysize,valsize,0,1,rows,cut)||
      btree_node_build_a(rt,a->block,rightoid,xid,subtype,0,n.level,fixed,keysize,valsize,0,1,rows+cut,cap-cut))goto internal_done;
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
    u64 nn=oldnodes+node_delta+1;if(btree_node_build_a(out[root_slot],a->block,oids[root_slot],xid,al4(oldb[0]+28),1,root.level+1,fixed,keysize,valsize,al4(oldb[0]+a->block-40),nn,rr,2)||btree_root_counts_a(a,out[root_slot],keys,nn))goto finish;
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
   result=btree_node_build_a(newb[parent],a->block,newoid[parent],xid,al4(oldb[parent]+28),parent==0,n.level,fixed,keysize,valsize,info,nodes,rows,n.n);}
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
/* Prepare (but never write) one new physical OMAP mapping version through the
 * generic COW path editor. Caller must reserve all output refs and publish the
 * resulting OMAP object/checkpoint under the transaction protocol. */
static int omap_mapping_edit_plan_a(Apfs*a,u64 root_ref,u64 oid,u64 version_xid,u64 target_block,
 u8**out,u64*oids,u64*refs,u8*used,unsigned capacity,u64*newroot,int*root_grew){
 if(!a||!a->io||!a->io->alloc||!a->io->free||!root_ref||!oid||oid>APFS_ID_MASK||!version_xid||version_xid<=a->xid||!physical_range_a(a,target_block,1)||
    !out||!oids||!refs||!used||!newroot||!root_grew)return -1;
 u8 key[16];aw64(key,oid);aw64(key+8,version_xid);u8*nodes[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;int result=-1;
 if(btree_path_find_a(a,root_ref,1,1,16,16,key,sizeof key,omap_key_compare_a,NULL,omap_read_ref_a,a,nodes,oldrefs,slots,APFS_DEPTH,&depth))return -1;
 for(unsigned j=0;j<depth;j++)if(al4(nodes[j]+28)!=11||al8(nodes[j]+8)!=oldrefs[j]||
    (al4(nodes[j]+24)&0xc0000000u)!=APFS_OBJECT_PHYSICAL)goto done;
 {const u8*f=nodes[0]+a->block-40;if(al4(f+4)!=a->block||al4(f+8)!=16||al4(f+12)!=16||!(al4(f)&16))goto done;}
 {u8 value[16];aw32(value,0);aw32(value+4,a->block);aw64(value+8,target_block);
  result=btree_path_edit_split_a(a,(const u8*const*)nodes,oldrefs,slots,depth,1,16,16,version_xid,0,key,sizeof key,value,sizeof value,
   omap_key_compare_a,NULL,out,oids,refs,used,capacity,newroot,root_grew);
 }
 if(result)goto done;
 for(unsigned j=0;j<capacity;j++)if(used[j]){
  int isroot=*root_grew?j==2*depth:j==0;ANode n;
  if(al4(out[j]+28)!=11||checksum_a(out[j],a->block)||node_fields_a(a,out[j],&n,16,16,isroot,-1,7)||!(n.flags&4))goto done;
  if(isroot){const u8*f=out[j]+a->block-40;if(al4(f+4)!=a->block||al4(f+8)!=16||al4(f+12)!=16||!(al4(f)&16))goto done;}
 }
 result=0;
done:btree_path_release_a(a,nodes,depth);if(result){memset(used,0,capacity);*newroot=0;*root_grew=0;}return result;
}

enum { APFS_TX_FILE_DATA,APFS_TX_METADATA,APFS_TX_CHECKPOINT_DATA,APFS_TX_CHECKPOINT_MAP,APFS_TX_PUBLISH };
enum { APFS_TX_FAILED=-1,APFS_TX_UNCERTAIN=-2 };
typedef struct {u64 block;u8*data;unsigned phase;} ApfsTxEntry;
typedef struct {Apfs*a;ApfsTxEntry*entry;unsigned count,capacity;int attempted,committed;} ApfsTx;
typedef struct {u64 block,bitmap_paddr;unsigned bitmap_index,bitmap_count;} ApfsIpAllocation;
static int spaceman_ip_alloc_cow_a(Apfs*,const u8*,size_t,const u8*,size_t,unsigned,u64,u64,u8*,u8*,ApfsIpAllocation*);
/* A transaction buffer never writes while being assembled. Callers must first
 * complete write-profile preflight and reserve fresh, unreachable COW blocks.
 * The final publish phase is singular; failure at it is reported as uncertain. */
static int tx_begin_a(ApfsTx*t,Apfs*a,unsigned capacity){
 if(!t||!a||!a->io||!a->io->write||!a->io->flush||a->fusion||a->sealed||a->block<4096||a->block%512||!capacity||capacity>4096)return -1;
 memset(t,0,sizeof *t);size_t bytes=(size_t)capacity*sizeof(ApfsTxEntry);t->entry=a->io->alloc(a->io->context,bytes);
 if(!t->entry)return -1;memset(t->entry,0,bytes);t->a=a;t->capacity=capacity;return 0;
}
static void tx_dispose_a(ApfsTx*t){
 if(!t||!t->a||!t->entry)return;for(unsigned j=0;j<t->count;j++)if(t->entry[j].data)t->a->io->free(t->a->io->context,t->entry[j].data);
 t->a->io->free(t->a->io->context,t->entry);memset(t,0,sizeof *t);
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
static int tx_stage_omap_object_a(ApfsTx*t,const u8*old,u64 new_paddr,u64 xid,u64 new_root){
 if(!t||!t->a)return -1;u8*copy=t->a->io->alloc(t->a->io->context,t->a->block);if(!copy)return -1;
 int rc=-1;if(omap_object_build_a(t->a,old,copy,new_paddr,xid,new_root))goto done;
 rc=tx_stage_a(t,APFS_TX_METADATA,new_paddr,copy);
done:t->a->io->free(t->a->io->context,copy);return rc;
}
static int tx_stage_spaceman_ip_alloc_a(ApfsTx*t,const u8*old_sm,size_t sm_bytes,
 const u8*old_bitmaps,size_t old_bitmaps_bytes,unsigned bitmap_index,u64 xid,u64 new_sm_paddr,ApfsIpAllocation*out){
 if(!t||!t->a||!t->a->block||sm_bytes!=t->a->block||!old_sm||!old_bitmaps||!new_sm_paddr||!out||
    !physical_range_a(t->a,new_sm_paddr,1))return -1;
 u32 bm_size=al4(old_sm+160);if(!bm_size||bm_size>SIZE_MAX/t->a->block||old_bitmaps_bytes!=(size_t)bm_size*t->a->block)return -1;
 u8*sm=t->a->io->alloc(t->a->io->context,sm_bytes),*bms=t->a->io->alloc(t->a->io->context,old_bitmaps_bytes);
 if(!sm||!bms){if(sm)t->a->io->free(t->a->io->context,sm);if(bms)t->a->io->free(t->a->io->context,bms);return -1;}
 ApfsIpAllocation alloc;int rc=-1;
 if(spaceman_ip_alloc_cow_a(t->a,old_sm,sm_bytes,old_bitmaps,old_bitmaps_bytes,bitmap_index,xid,new_sm_paddr,sm,bms,&alloc))goto done;
 u32 bitmap_off=al4(old_sm+304);
 for(u32 i=0;i<bm_size;i++)if(al2(old_sm+bitmap_off+(u64)i*2)!=al2(sm+bitmap_off+(u64)i*2)){
  u64 paddr=al8(old_sm+168)+al2(sm+bitmap_off+(u64)i*2);
  if(paddr==new_sm_paddr||paddr==alloc.block||tx_stage_a(t,APFS_TX_METADATA,paddr,bms+(size_t)i*t->a->block))goto done;
 }
 if(alloc.block==new_sm_paddr||tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,new_sm_paddr,sm))goto done;
 *out=alloc;rc=0;
done:t->a->io->free(t->a->io->context,sm);t->a->io->free(t->a->io->context,bms);return rc;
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
static int tx_write_phase_a(ApfsTx*t,unsigned phase){
 Apfs*a=t->a;u32 sectors=a->block/512;
 for(unsigned j=0;j<t->count;j++)if(t->entry[j].phase==phase){
  u64 at=t->entry[j].block*sectors;if(at>~(u64)0-sectors||at+sectors>a->io->sectors||a->io->write(a->io->context,at,sectors,t->entry[j].data))return -1;
 }return 0;
}
static int tx_commit_a(ApfsTx*t){
 if(!t||!t->a||!t->entry||t->attempted)return APFS_TX_FAILED;unsigned maps=0,publish=0;
 for(unsigned j=0;j<t->count;j++){maps+=t->entry[j].phase==APFS_TX_CHECKPOINT_MAP;publish+=t->entry[j].phase==APFS_TX_PUBLISH;}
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
#define APFS_OBJECT_EPHEMERAL 0x80000000u
static int checkpoint_map_blocks_a(Apfs*a,unsigned mappings,unsigned*out){
 if(!a||!out||!mappings||a->block<4096)return -1;u32 capacity=(a->block-40)/40;if(!capacity)return -1;
 u64 blocks=((u64)mappings+capacity-1)/capacity;if(blocks>UINT32_MAX)return -1;*out=(unsigned)blocks;return 0;
}
static int checkpoint_map_build_a(Apfs*a,u64 paddr,u64 xid,const ApfsCheckpointMapping*maps,unsigned count,
 int last,u8*out){
 if(!a||!a->io||!maps||!out||!paddr||!xid||!count||count>(a->block-40)/40||!physical_range_a(a,paddr,1))return -1;
 for(unsigned j=0;j<count;j++){
  const ApfsCheckpointMapping*m=&maps[j];unsigned type=m->type&0xffffu;
  if(m->type!=(APFS_OBJECT_EPHEMERAL|type)||
     (type!=2&&type!=3&&type!=5&&type!=17&&type!=18)||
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
 unsigned cap=(t->a->block-40)/40,at=0;
 for(unsigned j=0;j<expected;j++){
  unsigned n=MIN(cap,count-at);u64 block=desc_base+((u64)p->desc_start+j)%desc_blocks;
  if(!physical_range_a(t->a,block,1)||checkpoint_map_build_a(t->a,block,xid,maps+at,n,j+1==expected,page)||
     tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,block,page))goto done;
  at+=n;
 }
 rc=at==count?0:-1;
done:t->a->io->free(t->a->io->context,page);return rc;
}
/* Allocate one internal-pool data block while copy-on-writing every IP bitmap
 * touched by the new Spaceman block, the allocation, or replacement bitmap
 * pages. All replacement slots are removed from the old free-list before any
 * superseded slot is appended, so this transaction cannot recycle old pages. */
static int spaceman_ip_alloc_cow_a(Apfs*a,const u8*old_sm,size_t sm_bytes,
 const u8*old_bitmaps,size_t bitmaps_bytes,unsigned bitmap_index,u64 xid,u64 new_sm_paddr,
 u8*new_sm,u8*new_bitmaps,ApfsIpAllocation*out){
 enum {SM_IP_BLOCKS=152,SM_IP_BM_SIZE=160,SM_IP_BM_COUNT=164,SM_IP_BM_BASE=168,SM_IP_BASE=176,
       SM_IP_FREE_HEAD=296,SM_IP_FREE_TAIL=298,SM_IP_XID_OFF=300,SM_IP_BITMAP_OFF=304,
       SM_IP_FREE_NEXT_OFF=308,SM_STRUCT_SIZE=316,SM_FIXED_SIZE=320,SM_ARRAYS_MIN=2496};
 if(!a||!a->io||!a->io->alloc||!a->io->free||!a->block||!old_sm||!old_bitmaps||!new_sm||!new_bitmaps||!out||
    old_sm==new_sm||old_bitmaps==new_bitmaps||sm_bytes!=a->block||checksum_a(old_sm,sm_bytes)||
    al4(old_sm+24)!=(APFS_OBJECT_EPHEMERAL|5)||al4(old_sm+32)!=a->block||
    al4(old_sm+36)!=(u64)a->block*8||!al8(old_sm+16)||xid<=al8(old_sm+16)||
    al4(old_sm+SM_STRUCT_SIZE)<SM_FIXED_SIZE||al4(old_sm+SM_STRUCT_SIZE)>sm_bytes)return -1;
 u64 ip_count=al8(old_sm+SM_IP_BLOCKS),ip_bm_base=al8(old_sm+SM_IP_BM_BASE),ip_base=al8(old_sm+SM_IP_BASE);
 u32 bm_count_raw=al4(old_sm+SM_IP_BM_COUNT),bm_count=bm_count_raw&0x7fffffffu,bm_size=al4(old_sm+SM_IP_BM_SIZE);
 u64 bits_per_bitmap=(u64)a->block*8;
 if((ip_count>>63)||(bm_count_raw&0x80000000u)||!ip_count||ip_count>a->blocks||!bm_count||bm_count>0xfffeu||
    bm_count>ip_count||!bm_size||bm_size>0xfffeu||bm_size>bm_count||bitmap_index>=bm_size||
    bm_size!=ip_count/bits_per_bitmap+(ip_count%bits_per_bitmap!=0)||
    !arange(ip_base,ip_count,a->blocks)||!arange(ip_bm_base,bm_count,a->blocks)||
    bm_size>SIZE_MAX/a->block||bitmaps_bytes!=(size_t)bm_size*a->block)return -1;
 u32 xid_off=al4(old_sm+SM_IP_XID_OFF),bitmap_off=al4(old_sm+SM_IP_BITMAP_OFF),next_off=al4(old_sm+SM_IP_FREE_NEXT_OFF);
 u32 struct_size=al4(old_sm+SM_STRUCT_SIZE);u64 xid_bytes=(u64)bm_size*8,bitmap_bytes=(u64)bm_size*2,next_bytes=(u64)bm_count*2;
 u64 arrays_min=MAX((u64)struct_size,(u64)SM_ARRAYS_MIN);
 if(xid_off<arrays_min||bitmap_off<arrays_min||next_off<arrays_min||
    !arange(xid_off,xid_bytes,sm_bytes)||!arange(bitmap_off,bitmap_bytes,sm_bytes)||!arange(next_off,next_bytes,sm_bytes)||
    ((u64)xid_off<((u64)bitmap_off+bitmap_bytes)&&(u64)bitmap_off<((u64)xid_off+xid_bytes))||
    ((u64)xid_off<((u64)next_off+next_bytes)&&(u64)next_off<((u64)xid_off+xid_bytes))||
    ((u64)bitmap_off<((u64)next_off+next_bytes)&&(u64)next_off<((u64)bitmap_off+bitmap_bytes))||
    (al4(old_sm+144)&~1u)||al4(old_sm+148)!=16)return -1;
 if(new_sm_paddr<ip_base||new_sm_paddr-ip_base>=ip_count||!physical_range_a(a,new_sm_paddr,1))return -1;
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
  u64 paddr=ip_bm_base+slot;if(paddr<ip_base||paddr-ip_base>=ip_count)goto fail;
  u64 global=paddr-ip_base;u32 owner=(u32)(global/bits_per_bitmap);u64 local=global%bits_per_bitmap;
  const u8*bm=old_bitmaps+(size_t)owner*a->block;
  if(!(bm[local>>3]&(1u<<(local&7))))goto fail;
 }
 u64 new_sm_bit=new_sm_paddr-ip_base;u32 new_sm_index=(u32)(new_sm_bit/bits_per_bitmap);u64 new_sm_local=new_sm_bit%bits_per_bitmap;
 if(new_sm_index>=bm_size)goto fail;
 dirty[bitmap_index]=1;dirty[new_sm_index]=1;
 u32 pop_count=0,dirty_count=0;
 for(;;){int added=0;
  for(u32 i=0;i<bm_size;i++)if(dirty[i]&&slot_for[i]==0xffffu){
   if(pop_count>=queue_count)goto fail;
   u16 slot=queue[pop_count++];slot_for[i]=slot;dirty_count++;
   u64 paddr=ip_bm_base+slot;if(paddr<ip_base||paddr-ip_base>=ip_count)goto fail;
   u32 owner=(u32)((paddr-ip_base)/bits_per_bitmap);if(owner>=bm_size)goto fail;
   if(!dirty[owner]){dirty[owner]=1;added=1;}
  }
  if(!added){int pending=0;for(u32 i=0;i<bm_size;i++)if(dirty[i]&&slot_for[i]==0xffffu){pending=1;break;}
   if(!pending)break;
  }
 }
 /* Reserve every replacement bitmap page in the bitmap segment that owns it. */
 for(u32 i=0;i<bm_size;i++)if(dirty[i]){
  u64 paddr=ip_bm_base+slot_for[i];u64 global=paddr-ip_base;u32 owner=(u32)(global/bits_per_bitmap);u64 local=global%bits_per_bitmap;
  if(owner>=bm_size)goto fail;u8*bm=work_bitmaps+(size_t)owner*a->block;u8 mask=(u8)(1u<<(local&7));
  if(bm[local>>3]&mask)goto fail;bm[local>>3]|=mask;
 }
 {u8*bm=work_bitmaps+(size_t)new_sm_index*a->block;u8 mask=(u8)(1u<<(new_sm_local&7));
  if(bm[new_sm_local>>3]&mask)goto fail;bm[new_sm_local>>3]|=mask;}
 u64 target_base=(u64)bitmap_index*bits_per_bitmap,target_limit=MIN(bits_per_bitmap,ip_count-target_base),bit=0;
 u8*target_bm=work_bitmaps+(size_t)bitmap_index*a->block;
 while(bit<target_limit&&(target_bm[bit>>3]&(1u<<(bit&7))))bit++;
 if(bit==target_limit)goto fail;
 u64 allocated=target_base+bit;if(ip_base>~(u64)0-allocated||!physical_range_a(a,ip_base+allocated,1))goto fail;
 target_bm[bit>>3]|=(u8)(1u<<(bit&7));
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
 memcpy(new_sm,work_sm,sm_bytes);memcpy(new_bitmaps,work_bitmaps,bitmaps_bytes);
 *out=(ApfsIpAllocation){.block=ip_base+allocated,.bitmap_paddr=ip_bm_base+slot_for[bitmap_index],.bitmap_index=bitmap_index,.bitmap_count=dirty_count};
 a->io->free(a->io->context,scratch);a->io->free(a->io->context,state);return 0;
fail:a->io->free(a->io->context,scratch);a->io->free(a->io->context,state);return -1;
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
 memcpy(out,old,a->block);aw64(out+16,xid);aw32(out+128,p->desc_next);aw32(out+132,p->data_next);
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
 int rc=-1;if(checkpoint_superblock_build_a(t->a,oldnx,copy,xid,omap_paddr,spaceman_oid,p))goto done;
 if(tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,desc_paddr,copy)||tx_stage_a(t,APFS_TX_PUBLISH,0,copy))goto done;rc=0;
done:t->a->io->free(t->a->io->context,copy);return rc;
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
 AWalk w={.a=a,.remaining=a->blocks,.visit=visit,.arg=arg,.filtered=1,.oid=oid,.type=type};return walk_node_a(&w,a->root,0,-1,a->sealed?a->root_hash:NULL);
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
static int fext_find_a(Apfs*,ExtentQ*);
static i64 stream_read_a(Apfs*a,u64 stream,u64 size,u64 off,void*p,size_t n){
 if(off>=size)return 0;n=MIN((u64)n,size-off);size_t done=0;
 while(done<n){ExtentQ q={.stream=stream,.at=off+done};if((a->sealed?fext_find_a(a,&q):walk_key_a(a,stream,8,extent_a,&q))||!q.found)return -1;
  size_t take=MIN((u64)(n-done),q.end-q.at);if(!take)return -1;
  if(!q.physical)memset((u8*)p+done,0,take);else if(abytes(a,q.physical,(u8*)p+done,take))return -1;done+=take;
 }return done;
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
  if((mode!=0100000&&mode!=0040000)||al8(v+48)||al4(v+68))return -1;
  if(r->vn==92)return 0;
  unsigned bytes=r->vn-92;if(bytes<4)return -1;unsigned count=al2(v+92),used=al2(v+94),at=4+count*4;
  if(at>bytes||used>bytes-at)return -1;unsigned end=at+used;
  for(unsigned j=0;j<count;j++){
   const u8*d=v+96+j*4;unsigned size=al2(d+2);
   if(at>end||size>end-at||d[0]!=8||size!=40||d[1])return -1;
   at+=(size+7)&~7u;if(at>end)return -1;
  }
  return at==end?0:-1;
 }
 if(type==9){
  unsigned prefix=(a->features&9)?12:10;if(r->kn<prefix||r->vn<18)return -1;
  unsigned n=prefix==12?(al4(r->k+8)&1023):al2(r->k+8);
  if(!n||n>r->kn-prefix||utf8_a(r->k+prefix,n)||!al8(r->v))return -1;
  unsigned kind=al2(r->v+16)&15;return kind==4||kind==8?0:-1;
 }
 if(type==8){
  if(r->kn!=16||r->vn!=24)return -1;u64 length=al8(r->v)&0x00ffffffffffffffull,physical=al8(r->v+8);
  if((al8(r->v)>>56)||al8(r->v+16)||!length||!physical||length%a->block||!arange(physical,length/a->block,a->blocks))return -1;
  return 0;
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
 if(volumes!=1||a.fusion||a.sealed||a.role||!zero_uuid_a(a.group)||a.snap_meta||a.extref||
    a.optional||(a.features!=1&&a.features!=8)||a.snapshot_catalog)return FOREIGN_READ_ONLY;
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
