/* Independent legacy full-tree resolver vs shipping indexed resolver.
 * Reads the pinned external Apple corpus; never embeds or modifies it. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "/home/user/tinymacOS/storage/apfs.c"
static unsigned char*raw;static size_t raw_size;static long owned;static u64 reads,queries;
static int read_blocks_diff(void*x,u64 l,u32 n,void*p){(void)x;if(l>raw_size/512||n>raw_size/512-l)return -1;memcpy(p,raw+l*512,(size_t)n*512);reads++;return 0;}
static void*alloc_diff(void*x,size_t n){(void)x;void*p=calloc(1,n);assert(p);owned++;return p;}
static void free_diff(void*x,void*p){(void)x;if(p){assert(owned);owned--;free(p);}}
/* Retained pre-optimization algorithm, not another lookup into the index. */
static int legacy_visit(Apfs*a,const ARecord*r,void*arg){
 ASealOwner*q=arg;u64 id=al8(r->k)&APFS_ID_MASK;unsigned kind=al8(r->k)>>60;AFile f;int match=0;
 if(kind==3){InodeQ iq={.id=id,.f=&f};if(inode_visit_a(a,r,&iq))return -1;match=f.stream==q->stream&&(f.bsd&0x20);}
 else if(kind==4&&r->kn>=11&&r->vn>=52&&(al2(r->v)&3)==1&&al8(r->v+4)==q->stream){
  unsigned n=al2(r->k+8);static const char name[]="com.apple.ResourceFork";
  if(n!=sizeof name||r->kn!=10+n||memcmp(r->k+10,name,n))return 0;
  if(inode_a(a,id,&f))return -1;if(!(f.bsd&0x20))return 0;match=1;q->encoded=al8(r->v+12);
 }
 if(match){if(q->found&&q->file.id!=id)return -1;q->file=f;q->found=1;}return 0;
}
static int compare_owner(Apfs*a,ASealOwners*index,u64 stream){
 ASealOwner old={.stream=stream},now;AWalk walk={.a=a,.remaining=a->blocks,.visit=legacy_visit,.arg=&old};
 assert(!walk_node_a(&walk,a->root,0,-1,a->root_hash));if(old.found)assert(!compressed_size_a(a,&old.file));assert(!seal_owner_a(a,index,stream,&now));
 assert(old.stream==now.stream&&old.found==now.found&&old.encoded==now.encoded);
 if(old.found){assert(old.file.id==now.file.id&&old.file.stream==now.file.stream&&old.file.size==now.file.size&&old.file.flags==now.file.flags&&old.file.mode==now.file.mode&&old.file.bsd==now.file.bsd&&old.file.dir==now.file.dir&&old.file.special==now.file.special&&old.file.symlink==now.file.symlink&&old.file.resource==now.file.resource);}
 queries++;return 0;
}
static int compare_visit(Apfs*a,const ARecord*r,void*arg){if(r->kn>=8&&(al8(r->k)>>60)==13)return compare_owner(a,arg,al8(r->k)&APFS_ID_MASK);return 0;}
int main(int argc,char**argv){
 assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f&&!fseek(f,0,SEEK_END));long size=ftell(f);assert(size>0);raw_size=size;rewind(f);raw=malloc(raw_size);assert(raw&&fread(raw,1,raw_size,f)==raw_size);fclose(f);
 ForeignIo io={.sectors=raw_size/512,.logical_bytes=512,.read=read_blocks_diff,.alloc=alloc_diff,.free=free_diff};Apfs a;const char*inner;int slot;assert(!container_a(&a,&io)&&!path_a(&a,"/AppCryptex",&inner,&slot)&&slot>=0&&a.sealed);
 ASealOwners index={0};AWalk walk={.a=&a,.remaining=a.blocks,.visit=seal_owner_index_visit_a,.arg=&index};assert(!walk_node_a(&walk,a.root,0,-1,a.root_hash));u64 build_reads=reads;long index_allocs=owned;
 walk=(AWalk){.a=&a,.remaining=a.blocks,.visit=compare_visit,.arg=&index};assert(!walk_node_a(&walk,a.root,0,-1,a.root_hash));assert(queries==2001);
 for(unsigned b=0;b<256;b++)for(ASealOwnerEntry*e=index.bucket[b];e;e=e->next)assert(!compare_owner(&a,&index,e->owner.stream));
 assert(!compare_owner(&a,&index,~(u64)0));seal_owners_free_a(&a,&index);assert(!owned);free(raw);
 printf("PASS genuine APFS legacy full-tree/index differential: %llu owner queries including all 2001 hash segments, every indexed owner and absent stream; index build %llu block-read calls, %ld allocations; identical semantic fields, zero leaked allocations\n",(unsigned long long)queries,(unsigned long long)build_reads,index_allocs);return 0;
}
