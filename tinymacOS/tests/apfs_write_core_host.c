/* APFS metadata serializer unit tests. No source device/image is opened. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
static void lekey(u8*p,u64 id,unsigned type){aw64(p,id|((u64)type<<60));}
static int cmp_bytes(const u8*a,unsigned an,const u8*b,unsigned bn,void*x){(void)x;unsigned n=MIN(an,bn);int c=memcmp(a,b,n);return c?c:an<bn?-1:an>bn?1:0;}
static void*core_alloc(void*x,size_t n){(void)x;return malloc(n);}static void core_free(void*x,void*p){(void)x;free(p);}
typedef struct {u64 refs[3];const u8*blocks[3];} TreeMap;
static int read_tree_ref(void*x,u64 ref,u8*out){TreeMap*m=x;for(unsigned j=0;j<3;j++)if(m->refs[j]==ref){memcpy(out,m->blocks[j],4096);return 0;}return -1;}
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
 /* Copy-on-write one root-to-leaf path and update its separator/reference. */
 u8 rootnode[4096],leaf0[4096],leaf1[4096],newroot[4096],newleaf[4096];
 u8 pkey1[8],pkey2[8],pkey4[8],pkey8[8],pv0[24],pv1[24],pnew[24],ref201[8],ref202[8];
 lekey(pkey1,1,3);lekey(pkey2,2,3);lekey(pkey4,4,3);lekey(pkey8,8,3);memset(pv0,0x91,24);memset(pv1,0x92,24);memset(pnew,0x93,24);aw64(ref201,201);aw64(ref202,202);
 AWriteRecord l0[]={{pkey2,pv0,8,24},{pkey4,pv1,8,24}},l1[]={{pkey8,pv1,8,24}};
 assert(!btree_node_build_a(leaf0,4096,201,7,14,0,0,0,0,0,0,1,l0,2));
 assert(!btree_node_build_a(leaf1,4096,202,7,14,0,0,0,0,0,0,1,l1,1));
 AWriteRecord branches[]={{pkey2,ref201,8,8},{pkey8,ref202,8,8}};
 assert(!btree_node_build_a(rootnode,4096,200,7,14,1,1,0,0,0,0,3,branches,2));
 a.xid=7;TreeMap map={{200,201,202},{rootnode,leaf0,leaf1}};u8*found[APFS_DEPTH]={0};u64 oldrefs[APFS_DEPTH]={0};unsigned slots[APFS_DEPTH]={0},depth=0;
 assert(!btree_path_find_a(&a,200,0,0,0,0,pkey1,8,cmp_bytes,NULL,read_tree_ref,&map,found,oldrefs,slots,APFS_DEPTH,&depth));
 assert(depth==2&&oldrefs[1]==201&&slots[0]==0);u8*right[APFS_DEPTH]={0};u64 rightrefs[APFS_DEPTH]={0};unsigned rights[APFS_DEPTH]={0},rightdepth=0;
 assert(!btree_path_find_a(&a,200,0,0,0,0,pkey8,8,cmp_bytes,NULL,read_tree_ref,&map,right,rightrefs,rights,APFS_DEPTH,&rightdepth));
 assert(rightdepth==2&&rightrefs[1]==202&&rights[0]==1);btree_path_release_a(&a,right,rightdepth);
 const u8*oldpath[]={found[0],found[1]};u8*newpath[]={newroot,newleaf};u64 newids[]={200,301},newrefs[]={200,301};
 assert(!btree_path_edit_a(&a,oldpath,newpath,oldrefs,newids,newrefs,slots,depth,0,0,0,8,0,pkey1,8,pnew,24,cmp_bytes,NULL));
 btree_path_release_a(&a,found,depth);
 assert(!checksum_a(rootnode,4096)&&!checksum_a(leaf0,4096));
 assert(!node_fields_a(&a,newleaf,&n,0,0,0,0,7)&&!record_a(&n,0,&r)&&!memcmp(r.k,pkey1,8));
 assert(!node_fields_a(&a,newroot,&n,0,0,1,1,7)&&n.n==2&&!record_a(&n,0,&r)&&!memcmp(r.k,pkey1,8)&&al8(r.v)==301);
 u8 editedroot[4096];int was_split=0;assert(!btree_internal_child_edit_a(&a,rootnode,editedroot,NULL,204,0,8,1,0,0,0,0,201,pkey1,8,301,NULL,0,0,0,cmp_bytes,NULL,&was_split));
 assert(!was_split&&!node_fields_a(&a,editedroot,&n,0,0,1,1,7)&&!record_a(&n,0,&r)&&!memcmp(r.k,pkey1,8)&&al8(r.v)==301);
 /* Internal-root overflow inserts a sibling, then emits two ordered nodes. */
 u8 wideold[4096],wideleft[4096],wideright[4096],widekeys[95][26],widerefs[95][8],between[26]={0};AWriteRecord widerows[95];
 for(unsigned j=0;j<95;j++){memset(widekeys[j],0,26);widekeys[j][0]=(u8)(j+1);aw64(widerefs[j],7000+j);widerows[j]=(AWriteRecord){widekeys[j],widerefs[j],26,8};}
 assert(!btree_node_build_a(wideold,4096,800,7,14,1,1,0,0,0,0,100,widerows,95));between[0]=48;between[1]=1;was_split=0;
 assert(!btree_internal_child_edit_a(&a,wideold,wideleft,wideright,801,802,8,1,0,0,0,47,7047,widekeys[47],26,9001,between,26,9002,1,cmp_bytes,NULL,&was_split));
 assert(was_split&&!checksum_a(wideleft,4096)&&!checksum_a(wideright,4096));ANode wn;ARecord wr;assert(!node_fields_a(&a,wideleft,&wn,0,0,0,1,7));unsigned leftcount=wn.n;assert(leftcount>1);
 assert(!record_a(&wn,leftcount-1,&wr));u8 lastleft[26];memcpy(lastleft,wr.k,26);assert(!node_fields_a(&a,wideright,&wn,0,0,0,1,7));assert(!record_a(&wn,0,&wr)&&cmp_bytes(lastleft,26,wr.k,wr.kn,NULL)<0);
 unsigned rightcount=wn.n;assert(leftcount+rightcount==96);
 /* Overflowing a root leaf yields two valid, sorted non-root COW leaves. */
 u8 fullroot[4096],splitl[4096],splitr[4096],splitkey[8],splitval[240],fullkeys[15][8],fullvals[15][240];AWriteRecord fullrows[15];memset(splitval,0xA6,sizeof splitval);
 for(unsigned j=0;j<15;j++){lekey(fullkeys[j],10+j,3);memset(fullvals[j],(int)(0x30+j),240);fullrows[j]=(AWriteRecord){fullkeys[j],fullvals[j],8,240};}
 assert(!btree_node_build_a(fullroot,4096,400,7,14,1,0,0,0,0,0,1,fullrows,15));lekey(splitkey,25,3);
 assert(!btree_leaf_split_edit_a(&a,fullroot,splitl,splitr,401,402,8,1,0,0,0,0,splitkey,8,splitval,240,cmp_bytes,NULL));
 assert(!checksum_a(fullroot,4096)&&!checksum_a(splitl,4096)&&!checksum_a(splitr,4096));
 assert(!node_fields_a(&a,splitl,&n,0,0,0,0,7));unsigned splitcount=n.n;assert(splitcount>0&&splitcount<16);
 for(unsigned j=0;j<16;j++){ARecord q;if(j<splitcount){assert(!record_a(&n,j,&q));}else{assert(!node_fields_a(&a,splitr,&n,0,0,0,0,7)&&!record_a(&n,j-splitcount,&q));}
  u8 want[8];lekey(want,10+j,3);assert(!memcmp(q.k,want,8));assert(!memcmp(q.v,j==15?splitval:fullvals[j<15?j:14],240));}
 assert(!node_fields_a(&a,splitr,&n,0,0,0,0,7)&&splitcount+n.n==16);
 u8 grownroot[4096];assert(!btree_root_leaf_split_a(&a,fullroot,splitl,splitr,grownroot,401,402,403,501,502,503,8,0,0,0,0,splitkey,8,splitval,240,cmp_bytes,NULL));
 assert(!checksum_a(grownroot,4096)&&!node_fields_a(&a,grownroot,&n,0,0,1,1,7)&&n.n==2);
 assert(al8(grownroot+4096-16)==16&&al8(grownroot+4096-8)==3);
 assert(!record_a(&n,0,&r)&&al8(r.k)==((u64)3<<60|10)&&al8(r.v)==501);
 assert(!record_a(&n,1,&r)&&al8(r.k)==((u64)3<<60|18)&&al8(r.v)==502);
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
 puts("PASS APFS COW B-tree primitives: leaf/internal splits, root growth and path lookup/rewrite");
}
