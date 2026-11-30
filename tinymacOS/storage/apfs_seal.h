/* SPDX-License-Identifier: MIT
 * Whole-volume FS-node and file-data hash audit against an EXTERNAL anchor.
 * No keys or expected digests are inferred from the untrusted container.
 * The caller, not this parser, authenticates/provisions the anchor and retains
 * both immutable source stores for the complete audit and subsequent reads.
 * This is not an Apple Image4 certificate/boot-policy implementation.
 */
typedef struct {u64 id,block,end;u8 hash[64];int found;} ASealRange;
static int seal_range_visit_a(Apfs*a,const ARecord*r,void*arg){
 ASealRange*q=arg;if(!key_a(r,q->id,13))return 0;
 if(r->kn!=16||r->vn!=3+a->hash_size)return -1;u64 info=al8(r->k+8),start=info&0x00ffffffffffffffull;unsigned count=al2(r->v);
 /* Real macOS stores the starting logical byte offset, while hashed_len
  * is a count of filesystem blocks. Reject nonaligned addresses. */
 if(info>>56!=1||!count||r->v[2]!=a->hash_size||start%a->block)return -1;start/=a->block;
 if(count>~(u64)0/a->block-start)return -1;
 if(q->block<start||q->block-start>=count)return 0;if(q->found++)return -1;q->end=start+count;memcpy(q->hash,r->v+3,a->hash_size);return 0;
}
static int seal_cover_a(Apfs*a,u64 id,u64 start,u64 blocks){
 if(blocks>~(u64)0-start)return -1;u64 end=start+blocks;
 while(start<end){ASealRange q={.id=id,.block=start};if(walk_key_a(a,id,13,seal_range_visit_a,&q)||q.found!=1||q.end<=start)return -1;start=MIN(end,q.end);}return 0;
}
/* macOS hashes decompressed logical pages for decmpfs resource streams,
 * not the encoded ZBM resource bytes. The authenticated xattr binds owner
 * inode to stream; a conflicting/ambiguous ownership is never guessed. */
typedef struct {u64 stream,encoded;AFile file;int found;} ASealOwner;
/* One authenticated metadata traversal builds an audit-local ownership
 * index. Previously EVERY hash/fext record rescanned the complete FS tree,
 * causing quadratic metadata reads and repeated hashing in a real guest.
 * Buckets are not an entry cap: packed pages grow with discovered compressed
 * streams, or fail honestly on OOM. No index survives this immutable audit. */
typedef struct ASealOwnerEntry ASealOwnerEntry;
struct ASealOwnerEntry {ASealOwnerEntry*next;ASealOwner owner;int prepared;};
typedef struct ASealOwnerPage ASealOwnerPage;
struct ASealOwnerPage {ASealOwnerPage*next;unsigned used;ASealOwnerEntry entry[(4096-16)/sizeof(ASealOwnerEntry)];};
typedef struct {ASealOwnerEntry*bucket[256];ASealOwnerPage*pages;} ASealOwners;
static unsigned seal_owner_bucket_a(u64 id){id^=id>>33;id*=0xff51afd7ed558ccdull;id^=id>>33;return (unsigned)id&255;}
static int seal_owner_add_a(Apfs*a,ASealOwners*index,u64 stream,const AFile*f,u64 encoded){
 unsigned b=seal_owner_bucket_a(stream);ASealOwnerEntry*e=index->bucket[b];
 for(;e;e=e->next)if(e->owner.stream==stream)break;
 if(e){if(e->owner.file.id!=f->id||(encoded&&e->owner.encoded&&encoded!=e->owner.encoded))return -1;if(encoded)e->owner.encoded=encoded;return 0;}
 ASealOwnerPage*p=index->pages;
 if(!p||p->used>=sizeof p->entry/sizeof p->entry[0]){p=a->io->alloc(a->io->context,sizeof *p);if(!p)return -1;memset(p,0,sizeof *p);p->next=index->pages;index->pages=p;}
 e=&p->entry[p->used++];e->owner=(ASealOwner){.stream=stream,.encoded=encoded,.file=*f,.found=1};e->next=index->bucket[b];index->bucket[b]=e;return 0;
}
static void seal_owners_free_a(Apfs*a,ASealOwners*index){
 while(index->pages){ASealOwnerPage*p=index->pages;index->pages=p->next;a->io->free(a->io->context,p);}
}
static int seal_owner_index_visit_a(Apfs*a,const ARecord*r,void*arg){
 ASealOwners*index=arg;if(r->kn<8)return -1;u64 id=al8(r->k)&APFS_ID_MASK;unsigned kind=al8(r->k)>>60;AFile f;
 if(kind==3){InodeQ iq={.id=id,.f=&f};if(inode_visit_a(a,r,&iq))return -1;if(f.bsd&0x20)return seal_owner_add_a(a,index,f.stream,&f,0);}
 else if(kind==4&&r->kn>=11&&r->vn>=52&&(al2(r->v)&3)==1){
  unsigned n=al2(r->k+8);static const char name[]="com.apple.ResourceFork";
  if(n!=sizeof name||r->kn!=10+n||memcmp(r->k+10,name,n))return 0;
  if(inode_a(a,id,&f))return -1;if(f.bsd&0x20)return seal_owner_add_a(a,index,al8(r->v+4),&f,al8(r->v+12));
 }return 0;
}
static int seal_owner_a(Apfs*a,ASealOwners*index,u64 stream,ASealOwner*q){
 *q=(ASealOwner){.stream=stream};
 for(ASealOwnerEntry*e=index->bucket[seal_owner_bucket_a(stream)];e;e=e->next)if(e->owner.stream==stream){
  if(!e->prepared){if(compressed_size_a(a,&e->owner.file))return -1;e->prepared=1;}*q=e->owner;break;
 }return 0;
}
typedef struct {ApfsSealReport*report;ASealOwners*owners;u64 last_id,last_end;int seen;u8*scratch;} ASealWalk;
static int seal_record_a(Apfs*a,const ARecord*r,void*arg){
 ASealWalk*w=arg;if(r->kn<8)return -1;u64 id=al8(r->k)&APFS_ID_MASK;unsigned type=al8(r->k)>>60;
 if(type==3){
  AFile f;InodeQ q={.id=id,.f=&f};if(inode_visit_a(a,r,&q)||!q.found)return -1;
  if(f.size&&!f.dir&&!f.symlink&&!f.special&&!(f.bsd&0x20))if(seal_cover_a(a,f.stream,0,f.size/a->block+!!(f.size%a->block)))return -1;
 }
 if(type!=13)return 0;
 if(!id||r->kn!=16||r->vn!=3+a->hash_size)return -1;u64 info=al8(r->k+8),start=info&0x00ffffffffffffffull,count=al2(r->v);
 /* Real macOS stores the starting logical byte offset, while hashed_len
  * is a count of filesystem blocks. Reject nonaligned addresses. */
 if(info>>56!=1||!count||r->v[2]!=a->hash_size||start%a->block)return -1;start/=a->block;
 if(count>~(u64)0/a->block-start)return -1;
 if(w->seen&&(id<w->last_id||(id==w->last_id&&start<w->last_end)))return -1;w->seen=1;w->last_id=id;w->last_end=start+count;
 ASealOwner owner;if(seal_owner_a(a,w->owners,id,&owner))return -1;
 AHash hash;if(ah_init(&hash,a->hash_type))return -1;u64 at=start*a->block,left=count*a->block,end=at+left;
 while(left){size_t n=MIN(left,65536ull);
  if(owner.found){
   u64 rounded=owner.file.size/a->block+!!(owner.file.size%a->block);if(start>=rounded||count>rounded-start)return -1;
   memset(w->scratch,0,n);if(at<owner.file.size){size_t take=MIN((u64)n,owner.file.size-at);ACompressed context={a,&owner.file};AppleCompressed c=compression_a(&context);if(apple_compressed_read(&c,at,w->scratch,take)!=(i64)take)return -1;}
  }else if(stream_read_a(a,id,end,at,w->scratch,n)!=(i64)n)return -1;
  if(ah_update(&hash,w->scratch,n))return -1;at+=n;left-=n;
 }
 u8 actual[64];if(ah_final(&hash,actual)!=a->hash_size||memcmp(actual,r->v+3,a->hash_size))return -1;
 if(w->report->data_bytes>~(u64)0-count*a->block)return -1;w->report->data_bytes+=count*a->block;w->report->hash_segments++;return 0;
}
typedef struct {AFext fext;ASealOwners*owners;} ASealFext;
static int seal_fext_a(Apfs*a,const ARecord*r,void*arg){
 ASealFext*f=arg;if(fext_visit_a(a,r,&f->fext))return -1;u64 bytes=al8(r->v)&0x00ffffffffffffffull,id=al8(r->k);ASealOwner owner;if(seal_owner_a(a,f->owners,id,&owner))return -1;
 if(owner.found){if(!owner.encoded)return -1;u64 rounded=owner.encoded/a->block+!!(owner.encoded%a->block),start=al8(r->k+8)/a->block;if(start>=rounded||bytes/a->block>rounded-start)return -1;return seal_cover_a(a,id,0,owner.file.size/a->block+!!(owner.file.size%a->block));}
 return seal_cover_a(a,id,al8(r->k+8)/a->block,bytes/a->block);
}
int apfs_volume_verify_seal(ForeignIo*io,const char*path,const ApfsSealAnchor*anchor,ApfsSealReport*out){
 if(!out)return -1;*out=(ApfsSealReport){0};if(!anchor)return -3;
 Apfs a;const char*inner;int slot;if(container_a(&a,io)||path_a(&a,path,&inner,&slot)||slot<0||a.snapshot_catalog)return -1;
 while(*inner=='/')inner++;if(*inner||!a.sealed)return -2;
 if(!nonzero_a(anchor->volume_uuid,16)||anchor->hash_type!=a.hash_type||anchor->hash_size!=a.hash_size||anchor->snapshot_xid!=a.snapshot_xid||memcmp(anchor->volume_uuid,a.uuid,16)||memcmp(anchor->root_hash,a.root_hash,a.hash_size))return -3;
 u8*scratch=io->alloc(io->context,65536);if(!scratch)return -1;ApfsSealReport report={0};ASealOwners owners={0};ASealWalk arg={.report=&report,.owners=&owners,.scratch=scratch};
 AWalk index_walk={.a=&a,.remaining=a.blocks,.visit=seal_owner_index_visit_a,.arg=&owners};int result=walk_node_a(&index_walk,a.root,0,-1,a.root_hash);
 AWalk walk={.a=&a,.remaining=a.blocks,.visit=seal_record_a,.arg=&arg};if(!result)result=walk_node_a(&walk,a.root,0,-1,a.root_hash);
 if(!result){
  u64 root=a.fext;ExtentQ query={.stream=~(u64)0,.at=~(u64)0};ASealFext check={.fext={.q=&query},.owners=&owners};
  if(!a.fext_physical&&map_a(&a,a.volume_omap,root,&root))result=-1;
  else{AFixedWalk f={.a=&a,.remaining=a.blocks,.subtype=31,.physical=a.fext_physical,.visit=seal_fext_a,.arg=&check};result=fixed_walk_a(&f,root,0,-1);}
 }
 seal_owners_free_a(&a,&owners);io->free(io->context,scratch);if(result)return -1;report.external_anchor_matched=1;*out=report;return 0;
}
