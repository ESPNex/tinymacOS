/* APFS metadata serializer unit tests. No source device/image is opened. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
static void lekey(u8*p,u64 id,unsigned type){aw64(p,id|((u64)type<<60));}
static int cmp_bytes(const u8*a,unsigned an,const u8*b,unsigned bn,void*x){(void)x;unsigned n=MIN(an,bn);int c=memcmp(a,b,n);return c?c:an<bn?-1:an>bn?1:0;}
static void*core_alloc(void*x,size_t n){(void)x;return malloc(n);}static void core_free(void*x,void*p){(void)x;free(p);}
typedef struct {u64 refs[128];const u8*blocks[128];} TreeMap;
static int read_tree_ref(void*x,u64 ref,u8*out){TreeMap*m=x;for(unsigned j=0;j<128;j++)if(m->refs[j]==ref){memcpy(out,m->blocks[j],4096);return 0;}return -1;}
static int core_read_sectors(void*x,u64 sector,u32 count,void*out){TreeMap*m=x;for(unsigned j=0;j<128;j++)if(m->blocks[j]&&sector==m->refs[j]*8&&count==8){memcpy(out,m->blocks[j],4096);return 0;}return -1;}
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
 u8 planbuf[5][4096],*planout[5];u64 planoid[5],planref[5],published=0;u8 planused[5];for(unsigned j=0;j<5;j++){planout[j]=planbuf[j];planoid[j]=310+j;planref[j]=1310+j;}
 u64 planoldrefs[]={200,201};unsigned planslots[]={0,0};const u8*planold[]={rootnode,leaf0};int grew=0;
 assert(!btree_path_edit_split_a(&a,planold,planoldrefs,planslots,2,0,0,0,8,0,pkey1,8,pnew,24,cmp_bytes,NULL,planout,planoid,planref,planused,5,&published,&grew));
 assert(!grew&&published==planref[0]&&planused[0]&&planused[2]&&!planused[4]);
 assert(!node_fields_a(&a,planout[0],&n,0,0,1,1,7)&&al8(planout[0]+4096-16)==3&&al8(planout[0]+4096-8)==3);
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
 /* Propagate a non-root leaf split into its parent and publish a new in-memory root. */
 u8 pathleaf[4096],pathother[4096],pathroot[4096],k40[8],ref410[8],ref411[8];lekey(k40,40,3);aw64(ref410,410);aw64(ref411,411);
 assert(!btree_node_build_a(pathleaf,4096,410,7,14,0,0,0,0,0,0,1,fullrows,15));AWriteRecord otherrow={k40,pv1,8,24};
 assert(!btree_node_build_a(pathother,4096,411,7,14,0,0,0,0,0,0,1,&otherrow,1));AWriteRecord pathbranches[]={{fullkeys[0],ref410,8,8},{k40,ref411,8,8}};
 assert(!btree_node_build_a(pathroot,4096,500,7,14,1,1,0,0,0,0,3,pathbranches,2));aw64(pathroot+4096-16,16);checksum_set_a(pathroot,4096);
 TreeMap splitmap={{500,410,411},{pathroot,pathleaf,pathother}};u8*pathnodes[APFS_DEPTH]={0};u64 pathrefs[APFS_DEPTH]={0};unsigned pathslots[APFS_DEPTH]={0},pathdepth=0;
 assert(!btree_path_find_a(&a,500,0,0,0,0,splitkey,8,cmp_bytes,NULL,read_tree_ref,&splitmap,pathnodes,pathrefs,pathslots,APFS_DEPTH,&pathdepth));
 assert(pathdepth==2&&pathrefs[1]==410&&pathslots[0]==0);for(unsigned j=0;j<5;j++){planout[j]=planbuf[j];planoid[j]=510+j;planref[j]=1510+j;}
 assert(!btree_path_edit_split_a(&a,(const u8*const*)pathnodes,pathrefs,pathslots,pathdepth,0,0,0,8,0,splitkey,8,splitval,240,cmp_bytes,NULL,planout,planoid,planref,planused,5,&published,&grew));
 assert(!grew&&published==planref[0]&&planused[0]&&planused[2]&&planused[3]&&!planused[4]);
 assert(!node_fields_a(&a,planout[0],&n,0,0,1,1,7)&&n.n==3&&al8(planout[0]+4096-16)==17&&al8(planout[0]+4096-8)==4);
 assert(!record_a(&n,0,&r)&&al8(r.v)==planref[2]);assert(!record_a(&n,1,&r)&&al8(r.v)==planref[3]);assert(!record_a(&n,2,&r)&&al8(r.v)==411);
 btree_path_release_a(&a,pathnodes,pathdepth);
 /* Force a split of the internal root and verify the new level-two root/counts. */
 u8*wideimage=malloc(96u*4096u);assert(wideimage);u8*oldwide=wideimage;TreeMap wide_map={0};wide_map.refs[0]=900;wide_map.blocks[0]=oldwide;
 u8 fencekeys[95][26],fencerefs[95][8],manyvals[15][232],manykeys[15][26],insertwide[26]={0},newwidevalue[232],smallv[24]={7};AWriteRecord widebranches[95];
 for(unsigned j=0;j<95;j++){memset(fencekeys[j],0,26);fencekeys[j][0]=(u8)(j+1);aw64(fencerefs[j],1000+j);widebranches[j]=(AWriteRecord){fencekeys[j],fencerefs[j],26,8};
  u8*child=wideimage+(j+1)*4096;wide_map.refs[j+1]=1000+j;wide_map.blocks[j+1]=child;
  if(j==47){AWriteRecord many[15];for(unsigned z=0;z<15;z++){memset(manykeys[z],0,26);manykeys[z][0]=48;manykeys[z][1]=(u8)z;memset(manyvals[z],(int)(0x40+z),232);many[z]=(AWriteRecord){manykeys[z],manyvals[z],26,232};}
   assert(!btree_node_build_a(child,4096,1000+j,7,14,0,0,0,0,0,0,1,many,15));}
  else{AWriteRecord one={fencekeys[j],smallv,26,24};assert(!btree_node_build_a(child,4096,1000+j,7,14,0,0,0,0,0,0,1,&one,1));}
 }
 assert(!btree_node_build_a(oldwide,4096,900,7,14,1,1,0,0,0,0,96,widebranches,95));aw64(oldwide+4096-16,109);checksum_set_a(oldwide,4096);
 memset(newwidevalue,0xB1,sizeof newwidevalue);insertwide[0]=48;insertwide[1]=20;u8*widepath[APFS_DEPTH]={0};u64 wideoldrefs[APFS_DEPTH]={0};unsigned wideslots[APFS_DEPTH]={0},widedepth=0;
 assert(!btree_path_find_a(&a,900,0,0,0,0,insertwide,26,cmp_bytes,NULL,read_tree_ref,&wide_map,widepath,wideoldrefs,wideslots,APFS_DEPTH,&widedepth));assert(widedepth==2&&wideoldrefs[1]==1047&&wideslots[0]==47);
 u8 growthbuf[5][4096],*growthout[5],growthused[5];u64 growthoids[5],growthrefs[5],newwide_root=0;int rootgrew=0;
 for(unsigned j=0;j<5;j++){growthout[j]=growthbuf[j];growthoids[j]=2000+j;growthrefs[j]=3000+j;}
 assert(!btree_path_edit_split_a(&a,(const u8*const*)widepath,wideoldrefs,wideslots,widedepth,0,0,0,8,0,insertwide,26,newwidevalue,232,cmp_bytes,NULL,growthout,growthoids,growthrefs,growthused,5,&newwide_root,&rootgrew));
 assert(rootgrew&&newwide_root==growthrefs[4]&&growthused[0]&&growthused[1]&&growthused[2]&&growthused[3]&&growthused[4]);
 assert(!node_fields_a(&a,growthout[4],&n,0,0,1,2,7)&&n.n==2&&al8(growthout[4]+4096-16)==110&&al8(growthout[4]+4096-8)==99);
 assert(!record_a(&n,0,&r)&&al8(r.v)==growthrefs[0]);assert(!record_a(&n,1,&r)&&al8(r.v)==growthrefs[1]);
 assert(!node_fields_a(&a,growthout[0],&n,0,0,0,1,7));unsigned leftinternal=n.n;assert(!node_fields_a(&a,growthout[1],&n,0,0,0,1,7)&&leftinternal+n.n==96);
 btree_path_release_a(&a,widepath,widedepth);free(wideimage);
 /* Fixed-key object-map root leaf, then an internal child with 8-byte ptrs. */
 a.features=1;u8 dkey0[1024],dkey1[1024];unsigned dlen0=0,dlen1=0;
 assert(!catalog_drec_key_a(&a,77,"Straße",dkey0,sizeof dkey0,&dlen0));assert(!catalog_drec_key_a(&a,77,"STRASSE",dkey1,sizeof dkey1,&dlen1));
 assert(dlen0==12+sizeof "Straße"-1+1&&dlen1==12+sizeof "STRASSE"&&((al4(dkey0+8)^al4(dkey1+8))&0xfffffc00u)==0);
 assert(same_a(&a,"Straße","STRASSE")==1&&catalog_key_compare_a(dkey0,dlen0,dkey1,dlen1,NULL)!=0);
 /* Force a 22-bit hash collision: APFS compares original names, not lengths. */
 u8 coll0[16]={0},coll1[17]={0};aw64(coll0,77|((u64)9<<60));aw64(coll1,77|((u64)9<<60));
 aw32(coll0+8,(123u<<10)|4);aw32(coll1+8,(123u<<10)|5);memcpy(coll0+12,"zab",4);memcpy(coll1+12,"aaaZ",5);
 assert(catalog_key_compare_a(coll1,sizeof coll1,coll0,sizeof coll0,NULL)<0);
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
 /* Append a fixed-key OMAP mapping version without touching the backing medium. */
 u8 omapold[4096],omapoutbuf[3][4096],omapkeys[2][16]={{0}},omapvalues[2][16]={{0}},omapoutused[3];AWriteRecord omaprows[2];
 aw64(omapkeys[0],10);aw64(omapkeys[0]+8,5);aw64(omapkeys[1],20);aw64(omapkeys[1]+8,6);
 for(unsigned j=0;j<2;j++){aw32(omapvalues[j],0);aw32(omapvalues[j]+4,4096);aw64(omapvalues[j]+8,100+j*100);omaprows[j]=(AWriteRecord){omapkeys[j],omapvalues[j],16,16};}
 assert(!btree_node_build_a(omapold,4096,50,7,11,1,0,1,16,16,16,1,omaprows,2));aw32(omapold+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(omapold,4096);TreeMap omap_mem={0};omap_mem.refs[0]=50;omap_mem.blocks[0]=omapold;
 io.context=&omap_mem;io.read=core_read_sectors;io.sectors=8192;a.blocks=1024;a.xid=7;u8*omapout[3]={omapoutbuf[0],omapoutbuf[1],omapoutbuf[2]};u64 omapids[3]={51,52,53},omaprefs[3]={51,52,53},omaproot=0;int omapgrew=0;
 assert(!omap_mapping_edit_plan_a(&a,50,30,8,300,omapout,omapids,omaprefs,omapoutused,3,&omaproot,&omapgrew));
 assert(!omapgrew&&omaproot==51&&omapoutused[0]);assert(!checksum_a(omapout[0],4096)&&!node_fields_a(&a,omapout[0],&n,16,16,1,0,7)&&n.n==3);
 assert(!record_a(&n,2,&r)&&al8(r.k)==30&&al8(r.k+8)==8&&al4(r.v)==0&&al4(r.v+4)==4096&&al8(r.v+8)==300);
 u8 oldomapobj[4096]={0};aw64(oldomapobj+8,5);aw64(oldomapobj+16,7);aw32(oldomapobj+24,APFS_OBJECT_PHYSICAL|11);
 aw32(oldomapobj+40,APFS_OBJECT_PHYSICAL|2);aw64(oldomapobj+48,50);checksum_set_a(oldomapobj,4096);
 ApfsTx otx={.a=&a,.capacity=4};otx.entry=core_alloc(NULL,4*sizeof *otx.entry);assert(otx.entry);memset(otx.entry,0,4*sizeof *otx.entry);
 u8*stageout[3]={omapoutbuf[0],omapoutbuf[1],omapoutbuf[2]};u8 stageused[3];u64 stageids[3]={51,52,53},stagerefs[3]={51,52,53},stageroot=0;int stagegrew=0;
 assert(!tx_stage_omap_mapping_a(&otx,oldomapobj,60,50,30,8,300,stageout,stageids,stagerefs,stageused,3,&stageroot,&stagegrew));
 assert(stageroot==51&&!stagegrew&&otx.count==2&&otx.entry[0].block==51&&otx.entry[1].block==60);
 assert(!checksum_a(otx.entry[0].data,4096)&&!checksum_a(otx.entry[1].data,4096));
 assert((al4(otx.entry[0].data+24)&0xc0000000u)==APFS_OBJECT_PHYSICAL&&al8(otx.entry[0].data+8)==51);tx_dispose_a(&otx);
 io.context=NULL;io.read=NULL;
 /* Reject overflow and malformed output; never publish a partial node. */
 AWriteRecord huge={k0,v0,8,65535};memset(block,0xa5,sizeof block);
 assert(btree_node_build_a(block,sizeof block,9,1,14,1,0,0,0,0,0,1,&huge,1)<0);
 assert(checksum_a(block,sizeof block)<0);
 block[100]^=1;assert(checksum_a(block,sizeof block)<0);
 puts("PASS APFS COW B-tree/OMAP/catalog planner: recursive splits, mapping and Unicode DREC keys");
}
