/* APFS metadata serializer unit tests. No source device/image is opened. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
static void lekey(u8*p,u64 id,unsigned type){aw64(p,id|((u64)type<<60));}
static int cmp_bytes(const u8*a,unsigned an,const u8*b,unsigned bn,void*x){(void)x;unsigned n=MIN(an,bn);int c=memcmp(a,b,n);return c?c:an<bn?-1:an>bn?1:0;}
static void*core_alloc(void*x,size_t n){(void)x;return malloc(n);}static void core_free(void*x,void*p){(void)x;free(p);}
int main(void){
 u8 block[4096],edited[4096],k0[8],k1[8],k2[8],v0[24],v1[24],v2[24];AWriteRecord items[2];ANode n;ForeignIo io={.alloc=core_alloc,.free=core_free};Apfs a={.io=&io,.block=4096};
 lekey(k0,2,3);lekey(k1,11,3);memset(v0,0x31,sizeof v0);memset(v1,0x72,sizeof v1);
 items[0]=(AWriteRecord){k0,v0,sizeof k0,sizeof v0};items[1]=(AWriteRecord){k1,v1,sizeof k1,sizeof v1};
 assert(!btree_node_build_a(block,sizeof block,200,7,14,1,0,0,0,0,0,2,items,2));
 assert(!checksum_a(block,sizeof block));assert(!node_fields_a(&a,block,&n,0,0,1,0,7));
 ARecord r;assert(!record_a(&n,0,&r)&&r.kn==8&&r.vn==24&&!memcmp(r.k,k0,8)&&!memcmp(r.v,v0,24));
 assert(!record_a(&n,1,&r)&&!memcmp(r.k,k1,8)&&!memcmp(r.v,v1,24));
 lekey(k2,22,3);memset(v2,0x55,sizeof v2);
 assert(!btree_leaf_edit_a(&a,block,edited,200,8,1,0,0,0,0,k2,8,v2,24,cmp_bytes,NULL));
 assert(!checksum_a(edited,sizeof edited)&&!node_fields_a(&a,edited,&n,0,0,1,0,7)&&n.n==3);
 assert(!record_a(&n,2,&r)&&!memcmp(r.k,k2,8)&&!memcmp(r.v,v2,24));
 memset(v2,0x66,sizeof v2);assert(!btree_leaf_edit_a(&a,edited,block,200,9,1,0,0,0,0,k1,8,v2,24,cmp_bytes,NULL));
 assert(!node_fields_a(&a,block,&n,0,0,1,0,7)&&!record_a(&n,1,&r)&&!memcmp(r.v,v2,24));
 assert(!btree_leaf_edit_a(&a,block,edited,200,10,1,0,0,0,1,k0,8,NULL,0,cmp_bytes,NULL));
 assert(!node_fields_a(&a,edited,&n,0,0,1,0,7)&&n.n==2&&!record_a(&n,0,&r)&&!memcmp(r.k,k1,8));
 assert(!btree_leaf_edit_a(&a,edited,block,200,11,1,0,0,0,1,k1,8,NULL,0,cmp_bytes,NULL));
 assert(!node_fields_a(&a,block,&n,0,0,1,0,7)&&n.n==1);
 assert(btree_leaf_edit_a(&a,block,edited,200,12,1,0,0,0,1,k2,8,NULL,0,cmp_bytes,NULL)<0);
 /* Fixed-key object-map root leaf, then an internal child with 8-byte ptrs. */
 u8 fk0[16]={1},fk1[16]={2},fv0[16]={3},fv1[16]={4};
 items[0]=(AWriteRecord){fk0,fv0,16,16};items[1]=(AWriteRecord){fk1,fv1,16,16};
 assert(!btree_node_build_a(block,sizeof block,300,8,11,1,0,1,16,16,0,1,items,2));
 assert(!checksum_a(block,sizeof block));assert(!node_fields_a(&a,block,&n,16,16,1,0,7));
 assert(!record_a(&n,1,&r)&&r.kn==16&&r.vn==16&&!memcmp(r.k,fk1,16)&&!memcmp(r.v,fv1,16));
 u8 child_key[16]={5},child_ptr[8]={6};items[0]=(AWriteRecord){child_key,child_ptr,16,8};
 assert(!btree_node_build_a(block,sizeof block,301,8,11,0,1,1,16,16,0,2,items,1));
 assert(!checksum_a(block,sizeof block));assert(!node_fields_a(&a,block,&n,16,16,0,1,7));
 assert(!record_a(&n,0,&r)&&r.vn==8&&!memcmp(r.v,child_ptr,8));
 /* Reject overflow and malformed output; never publish a partial node. */
 AWriteRecord huge={k0,v0,8,65535};memset(block,0xa5,sizeof block);
 assert(btree_node_build_a(block,sizeof block,9,1,14,1,0,0,0,0,0,1,&huge,1)<0);
 assert(checksum_a(block,sizeof block)<0);
 block[100]^=1;assert(checksum_a(block,sizeof block)<0);
 puts("PASS APFS COW B-tree primitives: node serialization/checksums and no-split leaf insert/replace/remove");
}
