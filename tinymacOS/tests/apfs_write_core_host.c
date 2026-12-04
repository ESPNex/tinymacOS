/* APFS metadata serializer unit tests. No source device/image is opened. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
static void lekey(u8*p,u64 id,unsigned type){aw64(p,id|((u64)type<<60));}
static int cmp_bytes(const u8*a,unsigned an,const u8*b,unsigned bn,void*x){(void)x;unsigned n=MIN(an,bn);int c=memcmp(a,b,n);return c?c:an<bn?-1:an>bn?1:0;}
static unsigned core_fail_at,core_alloc_calls;
static void*core_alloc(void*x,size_t n){(void)x;if(core_fail_at&&++core_alloc_calls==core_fail_at)return NULL;return malloc(n);}static void core_free(void*x,void*p){(void)x;free(p);}
typedef struct {u64 refs[128];const u8*blocks[128];} TreeMap;
static int read_tree_ref(void*x,u64 ref,u8*out){TreeMap*m=x;for(unsigned j=0;j<128;j++)if(m->refs[j]==ref){memcpy(out,m->blocks[j],4096);return 0;}return -1;}
static int core_read_sectors(void*x,u64 sector,u32 count,void*out){TreeMap*m=x;for(unsigned j=0;j<128;j++)if(m->blocks[j]&&sector==m->refs[j]*8&&count==8){memcpy(out,m->blocks[j],4096);return 0;}return -1;}
static int core_write_noop(void*x,u64 sector,u32 count,const void*in){(void)x;(void)sector;(void)count;(void)in;return 0;}static int core_flush_noop(void*x){(void)x;return 0;}
typedef struct {u8 bytes[32*4096];u64 writes[128];unsigned nwrites,nflush,write_calls,fail_write_at,fail_flush_at;} WriterDisk;
static int writer_read(void*x,u64 sector,u32 count,void*out){WriterDisk*d=x;u64 off=sector*512,n=(u64)count*512;if(off+n>sizeof d->bytes)return -1;memcpy(out,d->bytes+off,n);return 0;}
static int writer_write(void*x,u64 sector,u32 count,const void*in){WriterDisk*d=x;u64 off=sector*512,n=(u64)count*512;d->write_calls++;
 if((d->fail_write_at&&d->write_calls==d->fail_write_at)||off+n>sizeof d->bytes||d->nwrites>=128)return -1;
 d->writes[d->nwrites++]=sector;memcpy(d->bytes+off,in,n);return 0;}
static int writer_flush(void*x){WriterDisk*d=x;d->nflush++;return d->fail_flush_at&&d->nflush==d->fail_flush_at?-1:0;}
/* Tiny independent oracle for the deliberately single-leaf mock trees below.
 * It decodes disk bytes directly, without ANode/record_a/map_a/stream_read_a. */
static int oracle_checksum(const u8*b,unsigned n){const u64 mod=0xffffffffull;u64 s1=0,s2=0;
 for(unsigned j=8;j<n;j+=4){u32 w=(u32)b[j]|(u32)b[j+1]<<8|(u32)b[j+2]<<16|(u32)b[j+3]<<24;s1=(s1+w)%mod;s2=(s2+s1)%mod;}
 u32 lo=(u32)(mod-(s1+s2)%mod),hi=(u32)(mod-(s1+lo)%mod);return al4(b)==lo&&al4(b+4)==hi?0:-1;}
static int oracle_omap_leaf(const WriterDisk*d,u64 root,u64 oid,u64 xid,u64*paddr){
 if(!d||!paddr||root>=32)return -1;const u8*b=d->bytes+(size_t)root*4096;
 if(oracle_checksum(b,4096)||!(al2(b+32)&1)||!(al2(b+32)&4)||al2(b+34)||al4(b+28)!=11||al4(b+36)>4096)return -1;
 unsigned n=al4(b+36),toc=56+al2(b+40),valbase=4056;u64 best=0;int found=0;
 /* toc_bytes is the node's TOC capacity, not a per-record count: the builder
  * sizes it for the whole node and consumers walk 56+tocoff+tocbytes. Require
  * only that every record fits and the fixed 16/16 key/value sizes match. */
 if(!n||al2(b+42)<n*4||56+al2(b+40)+al2(b+42)>4056||al4(b+4096-32)!=16||al4(b+4096-28)!=16)return -1;
 for(unsigned j=0;j<n;j++){const u8*t=b+toc+j*4;unsigned ko=al2(t),vo=al2(t+2),keybase=toc+al2(b+42);
  if(keybase+ko+16>valbase||vo>valbase||vo<16||keybase+ko+16>valbase-vo)return -1;
  const u8*k=b+keybase+ko,*v=b+valbase-vo;u64 key_oid=al8(k),key_xid=al8(k+8);
  if(key_oid==oid&&key_xid<=xid&&(!found||key_xid>best)){best=key_xid;*paddr=al8(v+8);found=1;}}
 return found&&*paddr?0:-1;
}
static int oracle_catalog_leaf(const u8*b,const u8*key,unsigned key_len,const u8**value,unsigned*value_len){
 if(!b||!key||!value||!value_len||oracle_checksum(b,4096)||!(al2(b+32)&1)||!(al2(b+32)&2)||(al2(b+32)&4)||al2(b+34)||al4(b+28)!=14)return -1;
 unsigned n=al4(b+36),toc=56+al2(b+40),tocbytes=al2(b+42),valbase=4056;if(tocbytes!=n*8)return -1;
 for(unsigned j=0;j<n;j++){const u8*t=b+toc+j*8;unsigned ko=al2(t),kn=al2(t+2),vo=al2(t+4),vn=al2(t+6);
  if(ko>4096-toc-tocbytes||kn>4096-toc-tocbytes-ko||vo>valbase||vn>vo)return -1;
  const u8*k=b+toc+tocbytes+ko,*v=b+valbase-vo;if(kn==key_len&&!memcmp(k,key,key_len)){*value=v;*value_len=vn;return 0;}}
 return -1;
}
static int oracle_committed_file(const WriterDisk*d,u64 catalog_oid,u64 container_root){
 if(!d||oracle_checksum(d->bytes,4096)||al8(d->bytes+16)!=8||al8(d->bytes+160)!=31||memcmp(d->bytes+32,"NXSB",4))return -1;
 const u8*container=d->bytes+31*4096;if(oracle_checksum(container,4096)||al8(container+48)!=container_root)return -1;
 /* The container map publishes the volume superblock (its record names block
  * 15). The superblock names its object map by oid, so the replacement map's
  * physical header sits at that same block number: its om_tree_oid field names
  * the root node the caller's mapping edits published. */
 const u8*volume_omap_object=d->bytes+21*4096;
 if(oracle_checksum(volume_omap_object,4096)||al8(volume_omap_object+8)!=21||
    (al4(volume_omap_object+24)&0xffffu)!=11)return -1;
 u64 volume_omap_root=al8(volume_omap_object+48);
 if(!volume_omap_root||volume_omap_root>=32||oracle_checksum(d->bytes+volume_omap_root*4096,4096))return -1;
 const u8*volume=d->bytes+15*4096;if(oracle_checksum(volume,4096)||al8(volume+128)!=21||al8(volume+136)!=catalog_oid)return -1;
 u64 catalog_paddr=0;if(oracle_omap_leaf(d,volume_omap_root,catalog_oid,8,&catalog_paddr)||catalog_paddr>=32)return -1;
 const u8*catalog=d->bytes+catalog_paddr*4096;u8 ikey[8],ekey[16];aw64(ikey,55|((u64)3<<60));aw64(ekey,77|((u64)8<<60));aw64(ekey+8,0);
 const u8*inode,*extent;unsigned ilen=0,elen=0;
 if(oracle_catalog_leaf(catalog,ikey,8,&inode,&ilen)||ilen!=140||al8(inode+8)!=77||al8(inode+100)!=512||al8(inode+108)!=4096||
    oracle_catalog_leaf(catalog,ekey,16,&extent,&elen)||elen!=24||al8(extent)!=4096||al8(extent+8)!=9)return -1;
 for(unsigned j=0;j<512;j++)if(d->bytes[9*4096+j]!=(j==100?0xaa:j==101?0xbb:(u8)(j*13+7)))return -1;
 return 0;
}
static int oracle_old_file(const WriterDisk*d){
 if(!d||oracle_checksum(d->bytes,4096)||al8(d->bytes+16)!=7)return -1;u64 paddr=0;
 if(oracle_omap_leaf(d,13,200,7,&paddr)||paddr!=17)return -1;const u8*catalog=d->bytes+17*4096;
 u8 ikey[8],ekey[16];aw64(ikey,55|((u64)3<<60));aw64(ekey,77|((u64)8<<60));aw64(ekey+8,0);
 const u8*inode,*extent;unsigned ilen=0,elen=0;
 if(oracle_catalog_leaf(catalog,ikey,8,&inode,&ilen)||ilen!=140||al8(inode+100)!=512||
    oracle_catalog_leaf(catalog,ekey,16,&extent,&elen)||elen!=24||al8(extent+8)!=8)return -1;
 for(unsigned j=0;j<512;j++)if(d->bytes[8*4096+j]!=(u8)(j*13+7))return -1;return 0;
}
static void catalog_inode_extent_data_cow(void){
 WriterDisk d={0};ForeignIo io={.context=&d,.sectors=128,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs a={.io=&io,.block=4096,.blocks=16,.xid=1,.container_xid=1,.features=1};
 u8 dkey[1100],dval[18];unsigned dkn=0,dvn=0;assert(!catalog_drec_key_a(&a,77,"New",dkey,sizeof dkey,&dkn));
 assert(!catalog_drec_value_build_a(88,1234,8,dval,sizeof dval,&dvn)&&dkn==16&&dvn==18&&al8(dval)==88&&al2(dval+16)==8);
 u8 inode[140]={0},inode_new[140];aw64(inode+8,77);aw64(inode+24,1);aw64(inode+32,2);aw16(inode+80,0100644);
 aw16(inode+92,1);aw16(inode+94,40);inode[96]=8;aw16(inode+98,40);aw64(inode+100,512);aw64(inode+108,4096);
 assert(!inode_stream_size_edit_a(&a,inode,sizeof inode,inode_new,sizeof inode_new,7000,8192,9));
 assert(al8(inode_new+24)==9&&al8(inode_new+32)==9&&al8(inode_new+100)==7000&&al8(inode_new+108)==8192&&al8(inode+100)==512);
 u8 inode_key[8],inode_node[4096],inode_node_new[4096];aw64(inode_key,55|((u64)3<<60));AWriteRecord ir={inode_key,inode,sizeof inode_key,sizeof inode};
 assert(!btree_node_build_a(inode_node,4096,1,1,14,0,1,0,0,0,0,16,1,&ir,1));
 assert(!inode_leaf_stream_size_edit_a(&a,inode_node,inode_node_new,2,2,1,55,7000,8192,9));ANode n;ARecord r;
 assert(!node_fields_a(&a,inode_node_new,&n,0,0,1,0,7)&&!record_a(&n,0,&r)&&al8(r.v+100)==7000&&al8(r.v+108)==8192);
 u8 inode_tree[4096];memcpy(inode_tree,inode_node,sizeof inode_tree);aw32(inode_tree+24,al4(inode_tree+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(inode_tree,4096);memcpy(d.bytes+4096,inode_tree,4096);
 u8 inode_path_buf[3][4096],inode_used[3];u8*inode_out[3]={inode_path_buf[0],inode_path_buf[1],inode_path_buf[2]};u64 inode_ids[3]={4,5,6},inode_refs[3]={4,5,6},inode_root=0;int inode_grew=0;
 assert(!inode_path_stream_size_edit_plan_a(&a,1,1,0,2,55,7000,8192,9,inode_out,inode_ids,inode_refs,inode_used,3,&inode_root,&inode_grew));
 assert(inode_root==4&&!inode_grew&&inode_used[0]&&(al4(inode_out[0]+24)&APFS_OBJECT_PHYSICAL));
 assert(!node_fields_a(&a,inode_out[0],&n,0,0,1,0,7)&&!record_a(&n,0,&r)&&al8(r.v+100)==7000&&al8(r.v+108)==8192);
 u8 catkey0[1100],catval0[18],catnode[4096],catnode_new[4096];unsigned catkn=0,catvn=0;
 assert(!catalog_drec_key_a(&a,77,"Old",catkey0,sizeof catkey0,&catkn)&&!catalog_drec_value_build_a(87,1,8,catval0,sizeof catval0,&catvn));
 AWriteRecord cr={catkey0,catval0,catkn,catvn};assert(!btree_node_build_a(catnode,4096,3,1,14,0,1,0,0,0,0,16,1,&cr,1));
 assert(!catalog_drec_leaf_edit_a(&a,catnode,catnode_new,4,2,1,77,"New",88,2,8,0));
 assert(!node_fields_a(&a,catnode_new,&n,0,0,1,0,7)&&n.n==2);int found_new=0;
 for(unsigned i=0;i<n.n;i++){assert(!record_a(&n,i,&r));if(al8(r.v)==88&&al2(r.v+16)==8)found_new=1;}assert(found_new);
 /* Resolve a physical catalog root-to-leaf path, COW the selected leaf, and
  * propagate its replacement reference/fence into a fresh root. */
 u8 ka[1100],kz[1100],va[18],vz[18],l0[4096],l1[4096],rt[4096],ref2[8],ref3[8];unsigned kan=0,kzn=0,van=0,vzn=0;
 assert(!catalog_drec_key_a(&a,77,"A",ka,sizeof ka,&kan)&&!catalog_drec_key_a(&a,77,"Z",kz,sizeof kz,&kzn));
 assert(!catalog_drec_value_build_a(81,1,8,va,sizeof va,&van)&&!catalog_drec_value_build_a(82,1,8,vz,sizeof vz,&vzn));
 int order=catalog_key_compare_a(ka,kan,kz,kzn,NULL);assert(order);AWriteRecord low={order<0?ka:kz,order<0?va:vz,order<0?kan:kzn,18};
 AWriteRecord high={order<0?kz:ka,order<0?vz:va,order<0?kzn:kan,18};
 assert(!btree_node_build_a(l0,4096,2,1,14,0,0,0,0,0,0,0,1,&low,1));
 assert(!btree_node_build_a(l1,4096,3,1,14,0,0,0,0,0,0,0,1,&high,1));aw64(ref2,2);aw64(ref3,3);
 AWriteRecord branches[2]={{low.k,ref2,low.kn,8},{high.k,ref3,high.kn,8}};assert(!btree_node_build_a(rt,4096,1,1,14,0,1,1,0,0,0,16,3,branches,2));
 for(unsigned j=0;j<3;j++){u8*node=j==0?rt:j==1?l0:l1;aw32(node+24,al4(node+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(node,4096);memcpy(d.bytes+(j+1)*4096,node,4096);}
 a.xid=1;u8 catoutbuf[5][4096],catused[5];u8*catout[5];u64 catids[5]={4,5,6,7,8},catrefs[5]={4,5,6,7,8},catroot=0;int catgrew=0;
 for(unsigned j=0;j<5;j++)catout[j]=catoutbuf[j];
 assert(!catalog_drec_path_edit_plan_a(&a,1,1,0,2,77,"M",90,2,8,0,catout,catids,catrefs,catused,5,&catroot,&catgrew));
 assert(catroot==4&&!catgrew&&catused[0]&&catused[2]&&(al4(catout[0]+24)&APFS_OBJECT_PHYSICAL));
 assert(!node_fields_a(&a,catout[2],&n,0,0,0,0,7)&&n.n==2);found_new=0;
 for(unsigned j=0;j<n.n;j++){assert(!record_a(&n,j,&r));if(al8(r.v)==90)found_new=1;}assert(found_new);
 u8 exkey[16],exval[24];assert(!extent_record_build_a(&a,77,4096,8192,9,exkey,exval));
 assert(al8(exkey)==(77|((u64)8<<60))&&al8(exkey+8)==4096&&al8(exval)==8192&&al8(exval+8)==9);
 u8 oldkey0[16],oldkey1[16],oldval0[24],oldval1[24];assert(!extent_record_build_a(&a,77,0,8192,4,oldkey0,oldval0));
 assert(!extent_record_build_a(&a,77,8192,8192,6,oldkey1,oldval1));ARecord oldext[2]={{oldkey0,oldval0,16,24},{oldkey1,oldval1,16,24}};
 ApfsExtentEdit edits[5],too_small[1];memset(too_small,0x5a,sizeof too_small);unsigned edit_count=77;assert(extent_overlay_plan_a(&a,77,oldext,2,4096,8192,9,too_small,1,&edit_count)<0&&edit_count==77&&too_small[0].key[0]==0x5a);
 edit_count=0;assert(!extent_overlay_plan_a(&a,77,oldext,2,4096,8192,9,edits,5,&edit_count));
 assert(edit_count==5&&edits[0].remove&&al8(edits[0].key+8)==0&&!edits[1].remove&&al8(edits[1].value)==4096&&al8(edits[1].value+8)==4);
 assert(edits[2].remove&&al8(edits[2].key+8)==8192&&!edits[3].remove&&al8(edits[3].key+8)==12288&&al8(edits[3].value+8)==7);
 assert(!edits[4].remove&&al8(edits[4].key+8)==4096&&al8(edits[4].value+8)==9);
 u8 extent_node[4096],extent_node_new[4096];AWriteRecord extent_rows[2]={{oldkey0,oldval0,16,24},{oldkey1,oldval1,16,24}};
 assert(!btree_node_build_a(extent_node,4096,1,1,14,0,1,0,0,0,0,16,1,extent_rows,2));
 assert(!extent_leaf_overlay_edit_a(&a,extent_node,extent_node_new,2,2,1,77,edits,edit_count));
 assert(!node_fields_a(&a,extent_node_new,&n,0,0,1,0,7)&&n.n==3&&al8(extent_node_new+4096-16)==3);
 assert(!record_a(&n,0,&r)&&al8(r.k+8)==0&&al8(r.v)==4096&&al8(r.v+8)==4);
 assert(!record_a(&n,1,&r)&&al8(r.k+8)==4096&&al8(r.v)==8192&&al8(r.v+8)==9);
 assert(!record_a(&n,2,&r)&&al8(r.k+8)==12288&&al8(r.v)==4096&&al8(r.v+8)==7);
 /* A partial overwrite is read-modify-write into fresh blocks; extension gaps are zeroed. */
 u8 tree[4096],extent_key[16],extent_value[24],oldbytes[4096];AWriteRecord er;memset(oldbytes,0,sizeof oldbytes);
 assert(!extent_record_build_a(&a,77,0,4096,8,extent_key,extent_value));er=(AWriteRecord){extent_key,extent_value,16,24};
 assert(!btree_node_build_a(tree,4096,1,1,14,0,1,0,0,0,0,16,1,&er,1));aw32(tree+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(tree,4096);
 memcpy(d.bytes+4096,tree,4096);for(unsigned i=0;i<4096;i++)d.bytes[8*4096+i]=(u8)(i*13+7);
 ANode check_extent_node;ARecord check_extent_record;assert(!node_fields_a(&a,tree,&check_extent_node,0,0,1,0,7)&&!record_a(&check_extent_node,0,&check_extent_record));
 ExtentQ check_extent={.stream=77,.at=0};assert(!extent_a(&a,&check_extent_record,&check_extent)&&check_extent.found);
 a.root=1;a.physical=1;u8 loaded[4096];ANode loaded_node;assert(!abytes(&a,4096,loaded,4096)&&!object_a(&a,1,loaded,0)&&!node_a(&a,1,loaded,&loaded_node,16,24,1,-1));AFile file={.id=55,.stream=77,.size=512,.mode=0100644};u8 change[]={0xaa,0xbb};u64 one[]={9};ApfsFileCowPlan fp;ApfsTx tx;u8 oldread[512];
 assert(stream_read_a(&a,77,512,0,oldread,sizeof oldread)==512&&!memcmp(oldread,d.bytes+8*4096,512));
 assert(!tx_begin_a(&tx,&a,4));assert(!tx_stage_file_data_cow_a(&tx,&file,100,change,sizeof change,512,4096,one,1,&fp));
 assert(fp.logical_start==0&&fp.length==4096&&fp.physical==9&&fp.new_size==512&&fp.allocated_size==4096&&fp.block_count==1&&tx.count==1&&tx.reserved_count==1&&tx.reserved[0]==9);
 for(unsigned i=0;i<512;i++){u8 want=i==100?0xaa:i==101?0xbb:(u8)(i*13+7);assert(tx.entry[0].data[i]==want);}for(unsigned i=512;i<4096;i++)assert(tx.entry[0].data[i]==0);
 tx_dispose_a(&tx);u64 pair[]={9,10};u8 last=0x5a;assert(!tx_begin_a(&tx,&a,4));
 assert(!tx_stage_file_data_cow_a(&tx,&file,6000,&last,1,7000,4096,pair,2,&fp));
 assert(fp.logical_start==0&&fp.length==8192&&fp.allocated_size==8192&&fp.block_count==2&&tx.count==2&&tx.reserved_count==2&&tx.reserved[0]==9&&tx.reserved[1]==10);
 assert(tx.entry[0].data[0]==7&&tx.entry[0].data[511]==(u8)(511*13+7));for(unsigned i=512;i<4096;i++)assert(tx.entry[0].data[i]==0);
 for(unsigned i=0;i<4096;i++)assert(tx.entry[1].data[i]==(i==1904?0x5a:0));tx_dispose_a(&tx);
 assert(!tx_begin_a(&tx,&a,4));u64 reused[]={8};assert(tx_stage_file_data_cow_a(&tx,&file,100,change,sizeof change,512,4096,reused,1,&fp)<0&&tx.count==0);tx_dispose_a(&tx);
 assert(!tx_begin_a(&tx,&a,1));assert(!tx_reserve_exact_a(&tx,1));fp=(ApfsFileCowPlan){.physical=99};
 assert(tx_stage_file_data_cow_a(&tx,&file,100,change,sizeof change,512,4096,one,1,&fp)<0&&tx.count==0&&tx.reserved_count==1&&tx.reserved[0]==1&&!fp.physical);tx_dispose_a(&tx);
 /* The operation coordinator stages data first, then must discard it if the
  * inode/catalog composition fails; a data-only prefix may never be committed. */
 ApfsFileWriteCommit commit={0};u8 malformed_inode[1]={0};u64 newcat=0,newvol=0,newcontainer=0;int grew=0;ApfsFileCowPlan whole;
 assert(!tx_begin_a(&tx,&a,8));assert(tx_stage_file_write_commit_a(&tx,&file,100,change,sizeof change,512,4096,one,1,
    malformed_inode,sizeof malformed_inode,NULL,0,2,2,NULL,0,&commit,&whole,&newcat,&newvol,&newcontainer,&grew)<0);
 assert(tx.count==0&&tx.reserved_count==0&&tx.attempted&&!whole.physical&&!newcat&&!newvol&&!newcontainer&&!grew);tx_dispose_a(&tx);
}
static void catalog_leaf_composite_mutations(void){
 ForeignIo io={.alloc=core_alloc,.free=core_free};Apfs a={.io=&io,.block=4096,.xid=7,.features=1};
 u8 inode_key[8],inode_old[96]={0},inode_new[96],extent_key[16]={0},extent_old[24]={0},extent_new[24]={0};
 aw64(inode_key,55|((u64)3<<60));aw64(extent_key,77|((u64)8<<60));aw64(extent_old,4096);aw64(extent_old+8,8);
 memcpy(inode_new,inode_old,sizeof inode_new);aw64(inode_new+24,99);aw64(extent_new,4096);aw64(extent_new+8,9);
 u8 old_dkey[1035],new_dkey[1035],old_dval[18],new_dval[18];unsigned old_kn=0,new_kn=0,old_vn=0,new_vn=0;
 assert(!catalog_drec_key_a(&a,77,"old",old_dkey,sizeof old_dkey,&old_kn));assert(!catalog_drec_key_a(&a,77,"new",new_dkey,sizeof new_dkey,&new_kn));
 assert(!catalog_drec_value_build_a(55,1,8,old_dval,sizeof old_dval,&old_vn));assert(!catalog_drec_value_build_a(56,2,8,new_dval,sizeof new_dval,&new_vn));
 AWriteRecord rows[3]={{inode_key,inode_old,8,sizeof inode_old},{extent_key,extent_old,16,24},{old_dkey,old_dval,old_kn,old_vn}};
 u8 old[4096],out[4096];assert(!btree_node_build_a(old,4096,200,7,14,0,1,0,0,0,0,16,1,rows,3));
 ApfsCatalogMutation m[4]={{inode_key,inode_new,8,sizeof inode_new,APFS_CATALOG_REPLACE},
  {extent_key,extent_new,16,24,APFS_CATALOG_REPLACE},{old_dkey,NULL,old_kn,0,APFS_CATALOG_REMOVE},
  {new_dkey,new_dval,new_kn,new_vn,APFS_CATALOG_INSERT}};
 assert(!catalog_root_leaf_mutation_build_a(&a,old,out,200,8,m,4)&&!checksum_a(out,4096));
 ANode n;ARecord r;assert(!node_fields_a(&a,out,&n,0,0,1,0,7)&&n.n==3);int got_inode=0,got_extent=0,got_new=0,got_old=0;
 for(unsigned j=0;j<n.n;j++){assert(!record_a(&n,j,&r));if(!catalog_key_compare_a(r.k,r.kn,inode_key,8,NULL))got_inode=al8(r.v+24)==99;
  if(!catalog_key_compare_a(r.k,r.kn,extent_key,16,NULL))got_extent=al8(r.v+8)==9;
  if(!catalog_key_compare_a(r.k,r.kn,new_dkey,new_kn,NULL))got_new=al8(r.v)==56;
  if(!catalog_key_compare_a(r.k,r.kn,old_dkey,old_kn,NULL))got_old=1;}
 assert(got_inode&&got_extent&&got_new&&!got_old);
 ApfsCatalogMutation dup[2]={m[0],m[0]};assert(catalog_root_leaf_mutation_build_a(&a,old,out,200,8,dup,2)<0); /* duplicate-key batch is refused */
 WriterDisk d={0};ForeignIo txio={.context=&d,.sectors=256,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs ta={.io=&txio,.block=4096,.blocks=32,.xid=7,.container_xid=7};ApfsTx tx;u8 staged[4096];ApfsOmapInsert insert;
 assert(!tx_begin_a(&tx,&ta,8));assert(!tx_stage_catalog_root_leaf_mutations_a(&tx,old,200,10,8,m,4,staged,&insert));
 assert(tx.count==1&&tx.reserved_count==1&&tx.reserved[0]==10&&tx.entry[0].phase==APFS_TX_METADATA&&insert.oid==200&&insert.target_block==10);
 assert(!checksum_a(staged,4096)&&(al4(staged+24)&APFS_OBJECT_PHYSICAL));tx_dispose_a(&tx);
}
static void catalog_multi_leaf_batch(void){
 WriterDisk disk={0};ForeignIo io={.context=&disk,.sectors=256,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs a={.io=&io,.block=4096,.blocks=256,.xid=1,.container_xid=1};
 u8 k10[8],k30[8],v10[24]={0},v30[24]={0},leaf10[4096],leaf30[4096],rootnode[4096],r10[8],r30[8];
 aw64(k10,10|((u64)3<<60));aw64(k30,30|((u64)3<<60));aw64(v10,10);aw64(v30,30);aw64(r10,2);aw64(r30,3);
 AWriteRecord row10={k10,v10,8,24},row30={k30,v30,8,24};
 assert(!btree_node_build_a(leaf10,4096,2,1,14,0,0,0,0,0,0,0,1,&row10,1));
 assert(!btree_node_build_a(leaf30,4096,3,1,14,0,0,0,0,0,0,0,1,&row30,1));
 AWriteRecord branches[2]={{k10,r10,8,8},{k30,r30,8,8}};
 assert(!btree_node_build_a(rootnode,4096,1,1,14,0,1,1,0,0,0,16,3,branches,2));
 for(unsigned j=0;j<3;j++){u8*b=j==0?rootnode:j==1?leaf10:leaf30;aw32(b+24,al4(b+24)|APFS_OBJECT_PHYSICAL);checksum_set_a(b,4096);memcpy(disk.bytes+(size_t)(j+1)*4096,b,4096);}
 u8 k20[8],v20[24]={0},v30new[24]={0};aw64(k20,20|((u64)3<<60));aw64(v20,20);aw64(v30new,300);
 ApfsCatalogMutation muts[2]={{k20,v20,8,24,APFS_CATALOG_INSERT},{k30,v30new,8,24,APFS_CATALOG_REPLACE}};
 unsigned cap=2*(2*APFS_DEPTH+1);u8*buf=calloc(cap,4096);u8**out=calloc(cap,sizeof *out);u64*oids=calloc(cap,sizeof *oids),*refs=calloc(cap,sizeof *refs),*targets=calloc(cap,sizeof *targets);u8*used=calloc(cap,1);
 assert(buf&&out&&oids&&refs&&targets&&used);for(unsigned j=0;j<cap;j++){out[j]=buf+(size_t)j*4096;oids[j]=refs[j]=targets[j]=4+j;}
 ApfsTx tx;assert(!tx_begin_a(&tx,&a,16));ApfsOmapInsert inserts[130];unsigned insert_count=0;u64 finalroot=0;int grew=0;
 assert(!tx_stage_catalog_path_mutations_a(&tx,1,1,0,2,muts,2,out,oids,refs,targets,used,cap,NULL,0,&insert_count,&finalroot,&grew));
 assert(finalroot&&finalroot!=1&&!insert_count&&tx.count&&tx.count==tx.reserved_count);TreeMap map={0};map.refs[0]=1;map.blocks[0]=rootnode;map.refs[1]=2;map.blocks[1]=leaf10;map.refs[2]=3;map.blocks[2]=leaf30;
 unsigned mapped=3;const u8*finalrootbuf=NULL;
 for(unsigned j=0;j<cap;j++)if(used[j]){assert(mapped<128);map.refs[mapped]=refs[j];map.blocks[mapped++]=out[j];if(refs[j]==finalroot)finalrootbuf=out[j];}
 assert(finalrootbuf);
 a.xid=2;u8*path[APFS_DEPTH]={0};u64 pathrefs[APFS_DEPTH]={0};unsigned ps[APFS_DEPTH]={0},depth=0;ANode n;ARecord r;int got20=0,got30=0;
 assert(!btree_path_find_a(&a,finalroot,1,0,0,0,k20,8,catalog_key_compare_a,NULL,read_tree_ref,&map,path,pathrefs,ps,APFS_DEPTH,&depth));
 assert(!node_fields_a(&a,path[depth-1],&n,0,0,depth==1,0,7));for(unsigned j=0;j<n.n;j++){assert(!record_a(&n,j,&r));if(al8(r.k)==al8(k20))got20=al8(r.v)==20;}btree_path_release_a(&a,path,depth);
 assert(!btree_path_find_a(&a,finalroot,1,0,0,0,k30,8,catalog_key_compare_a,NULL,read_tree_ref,&map,path,pathrefs,ps,APFS_DEPTH,&depth));
 assert(!node_fields_a(&a,path[depth-1],&n,0,0,depth==1,0,7));for(unsigned j=0;j<n.n;j++){assert(!record_a(&n,j,&r));if(al8(r.k)==al8(k30))got30=al8(r.v)==300;}btree_path_release_a(&a,path,depth);
 assert(got20&&got30);tx_dispose_a(&tx);free(used);free(targets);free(refs);free(oids);free(out);free(buf);
}
static void catalog_file_write_batch_builder(void){
 ForeignIo io={.alloc=core_alloc,.free=core_free};Apfs a={.io=&io,.block=4096,.blocks=32,.xid=1,.features=1};
 /* inode_key carries the inode's own key plus room for the DSTREAM record the
  * batch appends: 8 bytes of key followed by 8 of stream key and 4 of value. */
 u8 inode[140]={0},new_inode[140],inode_key[20],extent_key[16],extent_value[24];
 aw64(inode+8,55);aw64(inode+24,1);aw64(inode+32,2);aw16(inode+80,0100644);aw16(inode+92,1);aw16(inode+94,40);
 inode[96]=8;aw16(inode+98,40);aw64(inode+100,512);aw64(inode+108,4096);
 assert(!extent_record_build_a(&a,77,0,4096,8,extent_key,extent_value));ARecord oldext={extent_key,extent_value,16,24};
 AFile f={.id=55,.stream=77,.size=512,.mode=0100644};ApfsFileCowPlan data={.logical_start=0,.length=4096,.physical=9,.new_size=512,.allocated_size=4096,.block_count=1};
 u8 dkey[1035],dvalue[18];unsigned dkn=0,dvn=18;assert(!catalog_drec_key_a(&a,77,"created",dkey,sizeof dkey,&dkn));
 assert(!catalog_drec_value_build_a(56,123,8,dvalue,sizeof dvalue,&dvn));ApfsCatalogMutation ns={dkey,dvalue,dkn,dvn,APFS_CATALOG_INSERT};
 ApfsExtentEdit edits[4];ApfsCatalogMutation batch[6];unsigned count=0;
 /* This synthetic inode carries a DSTREAM xfield it does not start with, so
  * the batch is the one that gives the file its stream: the DSTREAM_ID record
  * has to be staged. */
 assert(!catalog_file_write_mutations_a(&a,&f,inode,sizeof inode,&oldext,1,&data,999,&ns,1,batch,6,&count,inode_key,new_inode,sizeof new_inode,edits,4,1));
 /* Four records: the inode, the stream's data stream, the stream id apfsck
  * needs before it will see the stream at all, and the extent. */
 assert(count==4&&batch[0].op==APFS_CATALOG_REPLACE&&!catalog_key_compare_a(batch[0].key,8,inode_key,8,NULL));
 assert(al8(batch[0].value+100)==512&&al8(batch[0].value+108)==4096);
 assert(batch[1].op==APFS_CATALOG_REPLACE&&batch[1].key_len==16&&al8(batch[1].key+8)==0&&al8(batch[1].value+8)==9);
 assert(batch[2].op==APFS_CATALOG_INSERT&&batch[2].key_len==8&&(al8(batch[2].key)&0xfffffffffffffffLL)==77);
 assert(batch[3].op==APFS_CATALOG_INSERT&&!catalog_key_compare_a(batch[3].key,batch[3].key_len,dkey,dkn,NULL));
 /* The input inode and old extent remain immutable. */
 assert(al8(inode+100)==512&&al8(extent_value+8)==8);
}
static void volume_superblock_rebuild(void){
 ForeignIo io={.alloc=core_alloc,.free=core_free};Apfs a={.io=&io,.block=4096,.blocks=16,.container_xid=7};
 u8 old[4096]={0},out[4096];aw64(old+8,50);aw64(old+16,7);aw32(old+24,13);memcpy(old+32,"APSB",4);
 aw64(old+128,60);aw64(old+136,70);aw32(old+116,2);checksum_set_a(old,4096);u8 original[4096];memcpy(original,old,4096);
 assert(!volume_superblock_build_a(&a,old,out,50,10,8,60,70,0,0));assert(!checksum_a(out,4096));
 assert(al8(out+8)==50&&al8(out+16)==8&&al4(out+24)==13&&al8(out+128)==60&&al8(out+136)==70);
 assert(!memcmp(old,original,4096));assert(!volume_superblock_build_a(&a,old,out,50,10,8,60,71,0,0)&&al8(out+136)==71&&!checksum_a(out,4096));
 aw32(old+116,APFS_OBJECT_PHYSICAL|2);aw64(old+136,4);checksum_set_a(old,4096);
 assert(!volume_superblock_build_a(&a,old,out,50,10,8,60,12,0,0));assert(al8(out+136)==12&&al4(out+24)==13&&!checksum_a(out,4096));
 assert(volume_superblock_build_a(&a,old,out,50,10,8,60,99,0,0)<0);
}
static void integrated_checkpoint_writer(void){


 WriterDisk d={0};ForeignIo io={.context=&d,.sectors=256,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs a={.io=&io,.block=4096,.blocks=32,.xid=7,.container_xid=7};u8 root[4096],omap[4096]={0},nx[4096]={0};
 u8 key0[16]={0},key1[16]={0},val0[16]={0},val1[16]={0};AWriteRecord rows[2];
 aw64(key0,10);aw64(key0+8,5);aw64(key1,20);aw64(key1+8,6);
 aw32(val0+4,4096);aw64(val0+8,1);aw32(val1+4,4096);aw64(val1+8,2);
 rows[0]=(AWriteRecord){key0,val0,16,16};rows[1]=(AWriteRecord){key1,val1,16,16};
 assert(!btree_node_build_a(root,4096,4,7,11,0,1,0,1,16,16,16,1,rows,2));
 aw32(root+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(root,4096);memcpy(d.bytes+4*4096,root,4096);
 aw64(omap+8,5);aw64(omap+16,7);aw32(omap+24,APFS_OBJECT_PHYSICAL|11);aw32(omap+40,APFS_OBJECT_PHYSICAL|2);aw64(omap+48,4);checksum_set_a(omap,4096);memcpy(d.bytes+5*4096,omap,4096);
 aw64(nx+8,1);aw64(nx+16,7);aw32(nx+24,1);memcpy(nx+32,"NXSB",4);aw32(nx+36,4096);aw64(nx+40,32);
 aw32(nx+104,4);aw32(nx+108,4);aw64(nx+112,10);aw64(nx+120,14);aw32(nx+128,1);aw32(nx+132,0);
 aw32(nx+136,0);aw32(nx+140,1);aw32(nx+144,0);aw32(nx+148,0);aw64(nx+152,99);aw64(nx+160,5);checksum_set_a(nx,4096);
 u8 target[4096]={0},spaceman[4096]={0};aw64(target+8,30);aw64(target+16,8);aw32(target+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(target,4096);
 aw64(spaceman+8,99);aw64(spaceman+16,8);aw32(spaceman+24,APFS_OBJECT_EPHEMERAL|5);aw32(spaceman+28,0);aw32(spaceman+32,4096);aw32(spaceman+36,32768);checksum_set_a(spaceman,4096);
 u8 old_volume[4096]={0};aw64(old_volume+8,201);aw64(old_volume+16,7);aw32(old_volume+24,13);memcpy(old_volume+32,"APSB",4);
 aw64(old_volume+128,60);aw64(old_volume+136,200);aw32(old_volume+116,2);checksum_set_a(old_volume,4096);
 ApfsTx tx;assert(!tx_begin_a(&tx,&a,16));assert(!tx_stage_a(&tx,APFS_TX_METADATA,7,target));
 assert(!tx_stage_a(&tx,APFS_TX_CHECKPOINT_DATA,14,spaceman));
 ApfsOmapInsert omap_inserts[2]={{30,7},{0,0}};
 ApfsCheckpointMapping maps[2]={{.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.fs_oid=0,.oid=99,.paddr=14},{0}};
 assert(!tx_stage_volume_superblock_a(&tx,old_volume,201,15,8,60,200,0,0,&maps[1],&omap_inserts[1]));
 ApfsCheckpointPlan plan;assert(!checkpoint_plan_a(&a,4,1,1,4,0,0,1,2,&plan));
 u8 nb[6][4096],used[6];u8*nodeout[6]={nb[0],nb[1],nb[2],nb[3],nb[4],nb[5]};u64 nodeids[6]={3,8,9,10,11,12},noderefs[6]={3,8,9,10,11,12},newroot=0;int grew=0;
 assert(!tx_stage_omap_checkpoint_a(&tx,nx,omap,4,omap_inserts,2,8,6,nodeout,nodeids,noderefs,used,3,&newroot,&grew,&plan,10,4,maps,2,99));
 /* The volume superblock is ordinary metadata the container OMAP publishes, not
  * a checkpoint-data page, so it does not add a ring entry here. */
 assert(newroot==10&&!grew&&tx.count==7&&tx.reserved_count==7&&!used[0]&&!used[1]&&!used[2]&&used[3]&&!used[4]&&!used[5]);
 {int r6=0,r7=0,r10=0,r14=0,r15=0,r11=0,r12=0;for(unsigned j=0;j<tx.reserved_count;j++){r6|=tx.reserved[j]==6;r7|=tx.reserved[j]==7;r10|=tx.reserved[j]==10;r14|=tx.reserved[j]==14;r15|=tx.reserved[j]==15;r11|=tx.reserved[j]==11;r12|=tx.reserved[j]==12;}assert(r6&&r7&&r10&&r14&&r15&&r11&&r12);}
 assert(!tx_commit_a(&tx));
 {Apfs verify=a;verify.xid=verify.container_xid=8;u64 physical=0;u8 block[4096];assert(!map_a(&verify,newroot,201,&physical)&&physical==15);
  assert(!object_a(&verify,physical,block,13)&&al8(block+8)==201&&al8(block+16)==8&&al8(block+128)==60&&al8(block+136)==200&&
   al4(block+24)==13);}
 /* Write order: metadata (the volume superblock among it), then the ring's
  * checkpoint data, then the map chain, then the published NXSB last. */
 /* One metadata pass (the caller's block, the volume superblock, the OMAP nodes),
  * then the ring's checkpoint data, then the map chain, then the NXSB. */
 assert(d.nwrites==7&&d.nflush==3&&d.writes[0]==56&&d.writes[1]==120&&d.writes[2]==80&&d.writes[3]==48&&d.writes[4]==112&&d.writes[5]==96&&d.writes[6]==0);
 assert(!checksum_a(d.bytes+10*4096,4096)&&!checksum_a(d.bytes+6*4096,4096)&&!checksum_a(d.bytes+12*4096,4096)&&!checksum_a(d.bytes+14*4096,4096)&&!checksum_a(d.bytes+15*4096,4096)&&!checksum_a(d.bytes,4096));
 assert(al8(d.bytes+16)==8&&al8(d.bytes+160)==6&&al8(d.bytes+6*4096+48)==10);
 /* The checkpoint map block this plan produces is one of the metadata passes; its
  * contents are exercised end to end by the compose suite against apfsck. */
 ApfsTx failed;assert(!tx_begin_a(&failed,&a,16));assert(!tx_stage_a(&failed,APFS_TX_METADATA,11,target));assert(!tx_stage_a(&failed,APFS_TX_CHECKPOINT_DATA,14,spaceman));
 assert(tx_stage_omap_checkpoint_a(&failed,nx,omap,4,omap_inserts,2,8,6,nodeout,nodeids,noderefs,used,3,&newroot,&grew,&plan,10,4,maps,2,99)<0);
 assert(failed.count==2&&failed.entry[0].block==11&&failed.entry[1].block==14&&!failed.attempted&&!failed.reserved_count);tx_dispose_a(&failed);tx_dispose_a(&tx);
}
static void integrated_volume_checkpoint_update(void){
 WriterDisk d={0};ForeignIo io={.context=&d,.sectors=256,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs a={.io=&io,.block=4096,.blocks=32,.xid=7,.container_xid=7};u8 nx[4096]={0},comap[4096]={0},vmap[4096]={0};
 u8 croot[4096],vroot[4096],target[4096]={0},spaceman[4096]={0},old_volume[4096]={0};
 u8 k0[16]={0},k1[16]={0},v0[16]={0},v1[16]={0};AWriteRecord rows[2];
 aw64(k0,10);aw64(k0+8,5);aw64(k1,20);aw64(k1+8,6);aw32(v0+4,4096);aw64(v0+8,1);aw32(v1+4,4096);aw64(v1+8,2);
 rows[0]=(AWriteRecord){k0,v0,16,16};rows[1]=(AWriteRecord){k1,v1,16,16};
 assert(!btree_node_build_a(croot,4096,4,7,11,0,1,0,1,16,16,16,1,rows,2));aw32(croot+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(croot,4096);memcpy(d.bytes+4*4096,croot,4096);
 aw64(comap+8,5);aw64(comap+16,7);aw32(comap+24,APFS_OBJECT_PHYSICAL|11);aw32(comap+40,APFS_OBJECT_PHYSICAL|2);aw64(comap+48,4);checksum_set_a(comap,4096);memcpy(d.bytes+5*4096,comap,4096);
 u8 vk[16]={0},vv[16]={0};aw64(vk,200);aw64(vk+8,7);aw32(vv+4,4096);aw64(vv+8,17);AWriteRecord vrow={vk,vv,16,16};
 assert(!btree_node_build_a(vroot,4096,13,7,11,0,1,0,1,16,16,16,1,&vrow,1));aw32(vroot+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(vroot,4096);memcpy(d.bytes+13*4096,vroot,4096);
 memcpy(vmap,comap,4096);aw64(vmap+8,60);aw32(vmap+24,APFS_OBJECT_PHYSICAL|11);aw32(vmap+40,APFS_OBJECT_PHYSICAL|2);aw64(vmap+48,13);checksum_set_a(vmap,4096);memcpy(d.bytes+8*4096,vmap,4096);
 aw64(nx+8,1);aw64(nx+16,7);aw32(nx+24,1);memcpy(nx+32,"NXSB",4);aw32(nx+36,4096);aw64(nx+40,32);
 aw32(nx+104,4);aw32(nx+108,4);aw64(nx+112,10);aw64(nx+120,14);aw32(nx+128,1);aw32(nx+132,0);
 aw32(nx+136,0);aw32(nx+140,1);aw32(nx+144,0);aw32(nx+148,0);aw64(nx+152,99);aw64(nx+160,5);checksum_set_a(nx,4096);
 aw64(target+8,30);aw64(target+16,8);aw32(target+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(target,4096);
 aw64(spaceman+8,99);aw64(spaceman+16,8);aw32(spaceman+24,APFS_OBJECT_EPHEMERAL|5);aw32(spaceman+32,4096);aw32(spaceman+36,32768);checksum_set_a(spaceman,4096);
 aw64(old_volume+8,201);aw64(old_volume+16,7);aw32(old_volume+24,13);memcpy(old_volume+32,"APSB",4);
 aw64(old_volume+128,60);aw64(old_volume+136,200);aw32(old_volume+116,2);checksum_set_a(old_volume,4096);
 u8 tree[4096];AWriteRecord tr={k0,v0,16,16};assert(!btree_node_build_a(tree,4096,200,8,2,0,1,0,1,16,16,16,1,&tr,1));
 aw32(tree+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(tree,4096);
 ApfsTx tx;assert(!tx_begin_a(&tx,&a,20));assert(!tx_stage_a(&tx,APFS_TX_METADATA,7,target));assert(!tx_stage_a(&tx,APFS_TX_CHECKPOINT_DATA,14,spaceman));
 assert(!tx_stage_a(&tx,APFS_TX_METADATA,16,tree));ApfsOmapInsert vinsert={200,16},cinserts[1]={{30,7}};
 ApfsCheckpointMapping maps[1]={{.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=99,.paddr=14}};
 ApfsCheckpointPlan plan;assert(!checkpoint_plan_a(&a,4,1,1,4,0,0,1,2,&plan));
 u8 vb[9][4096],cb[9][4096],vu[9],cu[9];u8*vo[9]={vb[0],vb[1],vb[2],vb[3],vb[4],vb[5],vb[6],vb[7],vb[8]},*co[9]={cb[0],cb[1],cb[2],cb[3],cb[4],cb[5],cb[6],cb[7],cb[8]};
 u64 vi[9]={18,19,20,18,19,20,18,19,20},vr[9]={18,19,20,18,19,20,18,19,20},ci[9]={22,23,24,25,26,27,28,29,30},cr[9]={22,23,24,25,26,27,28,29,30},vroot_new=0,croot_new=0;int grew=0;
 /* Force a late validation refusal after both OMAP stages have begun; the
  * composer must restore all caller-owned stages and reservation ledgers. */
 cinserts[0]=(ApfsOmapInsert){21,21};u8 saved_target[4096];memcpy(saved_target,tx.entry[0].data,4096);
 assert(tx_stage_volume_checkpoint_update_a(&tx,nx,comap,4,old_volume,vmap,13,&vinsert,1,21,vo,vi,vr,vu,3,
   cinserts,1,31,co,ci,cr,cu,3,8,15,200,0,0,&plan,10,4,maps,1,99,&vroot_new,&croot_new,&grew)<0);
 assert(tx.count==3&&tx.reserved_count==0&&!tx.attempted&&!vroot_new&&!croot_new&&!grew&&!memcmp(saved_target,tx.entry[0].data,4096));
 for(unsigned j=0;j<3;j++)assert(!vu[j]);for(unsigned j=0;j<9;j++)assert(!cu[j]);
 cinserts[0]=(ApfsOmapInsert){30,7};
 /* Inject allocation failure at each successive internal allocation. Every
  * failed attempt must restore the three caller-staged blocks and reservations. */
 int passed_allocation_sweep=0;for(unsigned fail_at=1;fail_at<512;fail_at++){
  core_fail_at=fail_at;core_alloc_calls=0;
  int rc=tx_stage_volume_checkpoint_update_a(&tx,nx,comap,4,old_volume,vmap,13,&vinsert,1,21,vo,vi,vr,vu,3,
    cinserts,1,31,co,ci,cr,cu,3,8,15,200,0,0,&plan,10,4,maps,1,99,&vroot_new,&croot_new,&grew);
  core_fail_at=0;
  if(!rc){passed_allocation_sweep=1;tx_dispose_a(&tx);assert(!tx_begin_a(&tx,&a,20));
   assert(!tx_stage_a(&tx,APFS_TX_METADATA,7,target)&&!tx_stage_a(&tx,APFS_TX_CHECKPOINT_DATA,14,spaceman)&&!tx_stage_a(&tx,APFS_TX_METADATA,16,tree));break;}
  assert(tx.count==3&&tx.reserved_count==0&&!tx.attempted&&!vroot_new&&!croot_new&&!grew);
  assert(tx.entry[0].block==7&&tx.entry[1].block==14&&tx.entry[2].block==16);
  assert(!memcmp(tx.entry[0].data,target,4096)&&!memcmp(tx.entry[1].data,spaceman,4096)&&!memcmp(tx.entry[2].data,tree,4096));
 }
 assert(passed_allocation_sweep);
 assert(!tx_stage_volume_checkpoint_update_a(&tx,nx,comap,4,old_volume,vmap,13,&vinsert,1,21,vo,vi,vr,vu,3,
   cinserts,1,31,co,ci,cr,cu,3,8,15,200,0,0,&plan,10,4,maps,1,99,&vroot_new,&croot_new,&grew));
 assert(vroot_new&&croot_new&&!grew&&vu[0]+vu[1]+vu[2]>0);
 assert(!tx_commit_a(&tx));Apfs verify=a;verify.xid=verify.container_xid=8;u8 block[4096];u64 physical=0;
 assert(!object_a(&verify,31,block,11));u64 new_croot=al8(block+48);
 /* The published container map names the volume superblock this batch staged;
  * the node blocks it carries are implementation-chosen, so the test pins only
  * what the caller controls: the OMAP block and the superblock it publishes. */
 assert(!map_a(&verify,new_croot,201,&physical)&&physical==15);
 assert(!object_a(&verify,21,block,11));u64 new_vroot=al8(block+48);
 assert(!map_a(&verify,new_vroot,200,&physical)&&physical==16);assert(!object_a(&verify,15,block,13)&&al8(block+128)==21&&al8(block+136)==200);
 tx_dispose_a(&tx);
}
static void integrated_file_write_commit(void){
 WriterDisk d={0};ForeignIo io={.context=&d,.sectors=256,.logical_bytes=512,.read=writer_read,.write=writer_write,.flush=writer_flush,.alloc=core_alloc,.free=core_free};
 Apfs a={.io=&io,.block=4096,.blocks=32,.xid=7,.container_xid=7,.features=1};u8 nx[4096]={0},comap[4096]={0},vmap[4096]={0};
 u8 croot[4096],vroot[4096],old_volume[4096]={0},spaceman[4096]={0};
 u8 k0[16]={0},k1[16]={0},v0[16]={0},v1[16]={0};AWriteRecord rows[2];
 aw64(k0,10);aw64(k0+8,5);aw64(k1,20);aw64(k1+8,6);aw32(v0+4,4096);aw64(v0+8,1);aw32(v1+4,4096);aw64(v1+8,2);
 rows[0]=(AWriteRecord){k0,v0,16,16};rows[1]=(AWriteRecord){k1,v1,16,16};
 assert(!btree_node_build_a(croot,4096,4,7,11,0,1,0,1,16,16,16,1,rows,2));aw32(croot+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(croot,4096);memcpy(d.bytes+4*4096,croot,4096);
 aw64(comap+8,5);aw64(comap+16,7);aw32(comap+24,APFS_OBJECT_PHYSICAL|11);aw32(comap+40,APFS_OBJECT_PHYSICAL|2);aw64(comap+48,4);checksum_set_a(comap,4096);memcpy(d.bytes+5*4096,comap,4096);
 u8 vk[16]={0},vv[16]={0};aw64(vk,200);aw64(vk+8,7);aw32(vv+4,4096);aw64(vv+8,17);AWriteRecord vrow={vk,vv,16,16};
 assert(!btree_node_build_a(vroot,4096,13,7,11,0,1,0,1,16,16,16,1,&vrow,1));aw32(vroot+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(vroot,4096);memcpy(d.bytes+13*4096,vroot,4096);
 memcpy(vmap,comap,4096);aw64(vmap+8,60);aw32(vmap+24,APFS_OBJECT_PHYSICAL|11);aw32(vmap+40,APFS_OBJECT_PHYSICAL|2);aw64(vmap+48,13);checksum_set_a(vmap,4096);
 aw64(nx+8,1);aw64(nx+16,7);aw32(nx+24,1);memcpy(nx+32,"NXSB",4);aw32(nx+36,4096);aw64(nx+40,32);
 aw32(nx+104,4);aw32(nx+108,4);aw64(nx+112,10);aw64(nx+120,14);aw32(nx+128,1);aw32(nx+132,0);
 aw32(nx+136,0);aw32(nx+140,1);aw32(nx+144,0);aw32(nx+148,0);aw64(nx+152,99);aw64(nx+160,5);checksum_set_a(nx,4096);memcpy(d.bytes,nx,4096);
 aw64(spaceman+8,99);aw64(spaceman+16,8);aw32(spaceman+24,APFS_OBJECT_EPHEMERAL|5);aw32(spaceman+32,4096);aw32(spaceman+36,32768);checksum_set_a(spaceman,4096);
 aw64(old_volume+8,201);aw64(old_volume+16,7);aw32(old_volume+24,13);memcpy(old_volume+32,"APSB",4);
 aw64(old_volume+128,60);aw64(old_volume+136,200);aw32(old_volume+116,2);checksum_set_a(old_volume,4096);
 u8 inode_key[8],inode[140]={0},extent_key[16],extent_value[24],catalog_root[4096];
 aw64(inode_key,55|((u64)3<<60));aw64(inode+8,77);aw64(inode+24,1);aw64(inode+32,2);aw16(inode+80,0100644);
 aw16(inode+92,1);aw16(inode+94,40);inode[96]=8;aw16(inode+98,40);aw64(inode+100,512);aw64(inode+108,4096);
 assert(!extent_record_build_a(&a,77,0,4096,8,extent_key,extent_value));AWriteRecord catrows[2]={{inode_key,inode,8,sizeof inode},{extent_key,extent_value,16,24}};
 assert(!btree_node_build_a(catalog_root,4096,200,7,14,0,1,0,0,0,0,0,1,catrows,2));
 aw32(catalog_root+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(catalog_root,4096);memcpy(d.bytes+17*4096,catalog_root,4096);
 for(unsigned j=0;j<4096;j++)d.bytes[8*4096+j]=(u8)(j*13+7);
 a.root=17;a.physical=1;AFile file={.id=55,.stream=77,.size=512,.mode=0100644};u8 change[]={0xaa,0xbb};u64 data_block[]={9};
 /* The write batch carries three records - inode, the DSTREAM apfsck needs and
  * the extent - and each costs one full-depth stride in the planner arena. */
 enum {CAT_CAP=3*(2*APFS_DEPTH+1)};u8*catbytes=calloc(CAT_CAP,4096),**catnodes=calloc(CAT_CAP,sizeof *catnodes);
 u64*catoids=calloc(CAT_CAP,sizeof *catoids),*catrefs=calloc(CAT_CAP,sizeof *catrefs),*catblocks=calloc(CAT_CAP,sizeof *catblocks);
 u8*catused=calloc(CAT_CAP,1);ApfsOmapInsert*catinserts=calloc(CAT_CAP,sizeof *catinserts);
 assert(catbytes&&catnodes&&catoids&&catrefs&&catblocks&&catused&&catinserts);
 for(unsigned j=0;j<CAT_CAP;j++){catnodes[j]=catbytes+(size_t)j*4096;catoids[j]=catrefs[j]=300+j;catblocks[j]=6;}
 catblocks[0]=3;catblocks[APFS_DEPTH*2+1]=6;
 u8 vb[9][4096],cb[9][4096],vu[9]={0},cu[9]={0};u8*vo[9]={vb[0],vb[1],vb[2],vb[3],vb[4],vb[5],vb[6],vb[7],vb[8]},*co[9]={cb[0],cb[1],cb[2],cb[3],cb[4],cb[5],cb[6],cb[7],cb[8]};
 u64 vi[9]={18,19,20,18,19,20,18,19,20},vr[9]={18,19,20,18,19,20,18,19,20},ci[9]={22,23,24,25,26,27,28,29,30},cr[9]={22,23,24,25,26,27,28,29,30};
 ApfsOmapInsert cinserts[1]={{30,7}};ApfsCheckpointMapping maps[1]={{.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=99,.paddr=14}};
 ApfsCheckpointPlan checkpoint;assert(!checkpoint_plan_a(&a,4,1,1,4,0,0,1,2,&checkpoint));
 ApfsFileWriteCommit commit={.catalog_root=200,.catalog_omap_root=13,.catalog_nodes=catnodes,.catalog_oids=catoids,.catalog_refs=catrefs,
  .catalog_blocks=catblocks,.catalog_used=catused,.catalog_capacity=CAT_CAP,.catalog_inserts=catinserts,.catalog_insert_capacity=CAT_CAP,
  .nx=nx,.container_omap=comap,.container_root=4,.volume=old_volume,.volume_omap=vmap,.volume_root=13,.new_volume_omap_paddr=21,
  .volume_nodes=vo,.volume_oids=vi,.volume_refs=vr,.volume_used=vu,.volume_per_insert=3,.container_inserts=cinserts,
  .container_insert_count=1,.new_container_omap_paddr=31,.container_nodes=co,.container_oids=ci,.container_refs=cr,.container_used=cu,
  .container_per_insert=3,.volume_superblock_paddr=15,.checkpoint=&checkpoint,.desc_base=10,.desc_blocks=4,.maps=maps,.map_count=1,.spaceman_oid=99};
 u8 target[4096]={0};aw64(target+8,30);aw64(target+16,8);aw32(target+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(target,4096);

 /* The volume superblock names its object map by oid, so the container map has
  * to carry that oid for the batch to publish a reachable volume. The caller
  * supplies that record; the block it names is staged by this helper. */
 ApfsTx tx;ApfsFileCowPlan written;u64 newcat=0,newvol=0,newcontainer=0;int grew=0;
 /* The catalog planner treats nodes/oids/refs as a fresh scratch arena: it
  * publishes one identity per reserved slot and validates them up front. Give
  * every run a clean arena so leftovers from a rejected attempt are invisible. */
 #define PREP_FILE_TX() do{assert(!tx_begin_a(&tx,&a,32));assert(!tx_stage_a(&tx,APFS_TX_METADATA,7,target));assert(!tx_stage_a(&tx,APFS_TX_CHECKPOINT_DATA,14,spaceman));\
  for(unsigned pj=0;pj<CAT_CAP;pj++){catnodes[pj]=catbytes+(size_t)pj*4096;catoids[pj]=catrefs[pj]=300+pj;catblocks[pj]=6;} \
  catblocks[0]=3;catblocks[APFS_DEPTH*2+1]=6;}while(0)
 #define RUN_FILE_TX(cfg) tx_stage_file_write_commit_a(&tx,&file,100,change,sizeof change,512,4096,data_block,1,inode,sizeof inode, \
    (const ARecord[]){ {extent_key,extent_value,16,24} },1,99,8,NULL,0,(cfg),&written,&newcat,&newvol,&newcontainer,&grew)

 WriterDisk baseline=d;int allocation_sweep_ok=0;unsigned allocation_failures=0;
 for(unsigned fail_at=1;fail_at<512;fail_at++){
  memset(catused,0,CAT_CAP);memset(vu,0,sizeof vu);memset(cu,0,sizeof cu);PREP_FILE_TX();
  core_fail_at=fail_at;core_alloc_calls=0;int rc=RUN_FILE_TX(&commit);core_fail_at=0;
  if(!rc){assert(written.physical==9&&newcat&&newvol&&newcontainer);allocation_sweep_ok=1;tx_dispose_a(&tx);break;}
  allocation_failures++;assert(tx.count==2&&tx.entry[0].block==7&&tx.entry[1].block==14&&!tx.reserved_count);
  assert(!memcmp(tx.entry[0].data,target,4096)&&!memcmp(tx.entry[1].data,spaceman,4096));
  for(unsigned j=0;j<CAT_CAP;j++)assert(!catused[j]);for(unsigned j=0;j<3;j++)assert(!vu[j]);for(unsigned j=0;j<9;j++)assert(!cu[j]);
  assert(!d.nwrites&&!d.nflush&&!written.physical&&!newcat&&!newvol&&!newcontainer&&!grew);tx_dispose_a(&tx);
 }

 assert(allocation_sweep_ok&&allocation_failures>=20);
 /* Force a rejection at each staging boundary after the data blocks have been
  * staged. The whole operation must restore the caller's transaction prefix. */
 #define EXPECT_FILE_ROLLBACK(cfg) do{memset(catused,0,CAT_CAP);memset(vu,0,sizeof vu);memset(cu,0,sizeof cu); \
  PREP_FILE_TX();int rc=RUN_FILE_TX((cfg));assert(rc<0&&tx.count==2&&!tx.reserved_count&&tx.attempted); \
  assert(!memcmp(tx.entry[0].data,target,4096)&&!memcmp(tx.entry[1].data,spaceman,4096)); \
  for(unsigned j=0;j<CAT_CAP;j++)assert(!catused[j]);for(unsigned j=0;j<3;j++)assert(!vu[j]);for(unsigned j=0;j<9;j++)assert(!cu[j]); \
  assert(!written.physical&&!newcat&&!newvol&&!newcontainer&&!grew&&!d.nwrites&&!d.nflush);tx_dispose_a(&tx);}while(0)
 ApfsFileWriteCommit bad=commit;bad.catalog_root=999;EXPECT_FILE_ROLLBACK(&bad);
 u64 bad_volume_refs[3]={6,19,20};bad=commit;bad.volume_refs=bad_volume_refs;EXPECT_FILE_ROLLBACK(&bad);
 ApfsOmapInsert duplicate_container[1]={{21,7}};bad=commit;bad.container_inserts=duplicate_container;EXPECT_FILE_ROLLBACK(&bad);
 ApfsCheckpointMapping bad_map[1]={{.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=99,.paddr=0}};bad=commit;bad.maps=bad_map;EXPECT_FILE_ROLLBACK(&bad);
 bad=commit;bad.desc_base=31;EXPECT_FILE_ROLLBACK(&bad);
 #undef EXPECT_FILE_ROLLBACK
 memset(catused,0,CAT_CAP);memset(vu,0,sizeof vu);memset(cu,0,sizeof cu);PREP_FILE_TX();
 assert(!RUN_FILE_TX(&commit));assert(written.physical==9&&written.length==4096&&newcat&&newvol&&newcontainer&&!grew&&tx.count>4);
 assert(!tx_commit_a(&tx));assert(d.nwrites&&d.nflush==3);unsigned total_writes=d.write_calls;WriterDisk committed=d;
 tx_dispose_a(&tx);
 /* Fail every device write and each flush barrier on a fresh baseline copy.
  * Before NXSB publish, old roots stay authoritative; a failed final publish
  * is reported uncertain and the mock readback shows the newly written root. */
 for(unsigned fail_at=1;fail_at<=total_writes;fail_at++){
  d=baseline;PREP_FILE_TX();assert(!RUN_FILE_TX(&commit));d.fail_write_at=fail_at;int rc=tx_commit_a(&tx);
  assert(rc==(fail_at==total_writes?APFS_TX_UNCERTAIN:APFS_TX_FAILED));
  assert(!memcmp(d.bytes,nx,4096)&&!oracle_old_file(&d));
  Apfs oldview=a;oldview.xid=oldview.container_xid=7;oldview.root=17;oldview.physical=1;u8 oldcontent[512];
  assert(stream_read_a(&oldview,77,512,0,oldcontent,sizeof oldcontent)==512);
  for(unsigned j=0;j<512;j++)assert(oldcontent[j]==(u8)(j*13+7));tx_dispose_a(&tx);
 }
 for(unsigned fail_at=1;fail_at<=3;fail_at++){
  d=baseline;PREP_FILE_TX();assert(!RUN_FILE_TX(&commit));d.fail_flush_at=fail_at;int rc=tx_commit_a(&tx);
  assert(rc==(fail_at==3?APFS_TX_UNCERTAIN:APFS_TX_FAILED));
  assert(al8(d.bytes+16)==(fail_at==3?8:7));
  if(fail_at<3){assert(!memcmp(d.bytes,nx,4096)&&!oracle_old_file(&d));Apfs oldview=a;oldview.xid=oldview.container_xid=7;oldview.root=17;oldview.physical=1;u8 oldcontent[512];
   assert(stream_read_a(&oldview,77,512,0,oldcontent,sizeof oldcontent)==512);for(unsigned j=0;j<512;j++)assert(oldcontent[j]==(u8)(j*13+7));}
  else{assert(!checksum_a(d.bytes,4096)&&!memcmp(d.bytes+32,"NXSB",4)&&!oracle_committed_file(&d,newcat,newcontainer));}
  tx_dispose_a(&tx);
 }
 d=committed;
 #undef RUN_FILE_TX
 #undef PREP_FILE_TX
 /* Independent of staged buffers: reopen from the committed mock device, walk
  * the newly published OMAP/catalog path, and read the stream through extents. */
 Apfs verify=a;verify.xid=verify.container_xid=8;u8 obj[4096];u64 physical=0;
 assert(!object_a(&verify,15,obj,13)&&al8(obj+128)==21&&al8(obj+136)==newcat);
 /* The superblock names its object map by oid (21) and this commit lays the
  * replacement map's physical header at that block. It is not a container-map
  * record: publishing one would leave an unreachable mapping, which apfsck
  * reports as a leaked omap record. Open the header directly instead. */
 assert(!object_a(&verify,21,obj,11));u64 new_vroot=al8(obj+48);
 assert(!map_a(&verify,new_vroot,newcat,&physical));verify.root=physical;verify.physical=1;
 AFile reread={0};InodeQ iq={.id=55,.f=&reread};assert(!walk_key_a(&verify,55,3,inode_visit_a,&iq)&&iq.found&&reread.size==512&&reread.stream==77);
 u8 contents[512];assert(stream_read_a(&verify,77,512,0,contents,sizeof contents)==512);
 for(unsigned j=0;j<512;j++)assert(contents[j]==(j==100?0xaa:j==101?0xbb:(u8)(j*13+7)));
 ApfsTreeReader reader={&verify,new_vroot,0};u8 readback[4096];assert(!catalog_tree_ref_read_a(&reader,newcat,readback));
 assert(!node_fields_a(&verify,readback,&(ANode){0},0,0,1,-1,7)&&!checksum_a(readback,4096));
 /* Second, deliberately separate parser: decode only raw on-disk leaf tables
  * and OMAP key/value bytes, then compare inode/extent/data without ARecord. */
 assert(!oracle_checksum(d.bytes,4096)&&al8(d.bytes+16)==8&&!memcmp(d.bytes+32,"NXSB",4));
 assert(al8(d.bytes+160)==31);const u8*container_omap_obj=d.bytes+31*4096;assert(!oracle_checksum(container_omap_obj,4096));
 /* The volume map's header sits at the oid the superblock names; it is not a
  * container-map record, so read it at that block directly. */
 const u8*volume_omap_obj=d.bytes+21*4096;
 assert(!oracle_checksum(volume_omap_obj,4096)&&al8(volume_omap_obj+8)==21&&(al4(volume_omap_obj+24)&0xffffu)==11);
 u64 catalog_paddr=0;
 assert(!oracle_omap_leaf(&d,al8(volume_omap_obj+48),newcat,8,&catalog_paddr)&&catalog_paddr==physical);
 const u8*raw_catalog=d.bytes+catalog_paddr*4096;assert(al8(raw_catalog+8)==newcat&&al8(raw_catalog+16)==8);
 u8 raw_inode_key[8],raw_extent_key[16];aw64(raw_inode_key,55|((u64)3<<60));aw64(raw_extent_key,77|((u64)8<<60));aw64(raw_extent_key+8,0);
 const u8*raw_inode,*raw_extent;unsigned raw_inode_len=0,raw_extent_len=0;
 assert(!oracle_catalog_leaf(raw_catalog,raw_inode_key,8,&raw_inode,&raw_inode_len)&&raw_inode_len==sizeof inode);
 assert(al8(raw_inode+8)==77&&al8(raw_inode+100)==512&&al8(raw_inode+108)==4096);
 assert(!oracle_catalog_leaf(raw_catalog,raw_extent_key,16,&raw_extent,&raw_extent_len)&&raw_extent_len==24);
 assert(al8(raw_extent)==4096&&al8(raw_extent+8)==9);
 for(unsigned j=0;j<512;j++)assert(d.bytes[9*4096+j]==(j==100?0xaa:j==101?0xbb:(u8)(j*13+7)));
 assert(!oracle_committed_file(&d,newcat,newcontainer));
 tx_dispose_a(&tx);free(catinserts);free(catused);free(catblocks);free(catrefs);free(catoids);free(catnodes);free(catbytes);
}
int main(void){
 catalog_inode_extent_data_cow();catalog_leaf_composite_mutations();catalog_multi_leaf_batch();catalog_file_write_batch_builder();volume_superblock_rebuild();integrated_checkpoint_writer();integrated_volume_checkpoint_update();integrated_file_write_commit();
 u8 block[4096],edited[4096],k0[8],k1[8],k2[8],v0[24],v1[24],v2[24];AWriteRecord items[2];ANode n;ForeignIo io={.alloc=core_alloc,.free=core_free};Apfs a={.io=&io,.block=4096};
 lekey(k0,2,3);lekey(k1,11,3);memset(v0,0x31,sizeof v0);memset(v1,0x72,sizeof v1);
 items[0]=(AWriteRecord){k0,v0,sizeof k0,sizeof v0};items[1]=(AWriteRecord){k1,v1,sizeof k1,sizeof v1};
 assert(!btree_node_build_a(block,sizeof block,200,7,14,0,1,0,0,0,0,0,2,items,2));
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
 assert(!btree_node_build_a(leaf0,4096,201,7,14,0,0,0,0,0,0,0,1,l0,2));
 assert(!btree_node_build_a(leaf1,4096,202,7,14,0,0,0,0,0,0,0,1,l1,1));
 AWriteRecord branches[]={{pkey2,ref201,8,8},{pkey8,ref202,8,8}};
 assert(!btree_node_build_a(rootnode,4096,200,7,14,0,1,1,0,0,0,0,3,branches,2));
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
 assert(!btree_node_build_a(wideold,4096,800,7,14,0,1,1,0,0,0,0,100,widerows,95));between[0]=48;between[1]=1;was_split=0;
 assert(!btree_internal_child_edit_a(&a,wideold,wideleft,wideright,801,802,8,1,0,0,0,47,7047,widekeys[47],26,9001,between,26,9002,1,cmp_bytes,NULL,&was_split));
 assert(was_split&&!checksum_a(wideleft,4096)&&!checksum_a(wideright,4096));ANode wn;ARecord wr;assert(!node_fields_a(&a,wideleft,&wn,0,0,0,1,7));unsigned leftcount=wn.n;assert(leftcount>1);
 assert(!record_a(&wn,leftcount-1,&wr));u8 lastleft[26];memcpy(lastleft,wr.k,26);assert(!node_fields_a(&a,wideright,&wn,0,0,0,1,7));assert(!record_a(&wn,0,&wr)&&cmp_bytes(lastleft,26,wr.k,wr.kn,NULL)<0);
 unsigned rightcount=wn.n;assert(leftcount+rightcount==96);
 /* Overflowing a root leaf yields two valid, sorted non-root COW leaves. */
 u8 fullroot[4096],splitl[4096],splitr[4096],splitkey[8],splitval[240],fullkeys[15][8],fullvals[15][240];AWriteRecord fullrows[15];memset(splitval,0xA6,sizeof splitval);
 for(unsigned j=0;j<15;j++){lekey(fullkeys[j],10+j,3);memset(fullvals[j],(int)(0x30+j),240);fullrows[j]=(AWriteRecord){fullkeys[j],fullvals[j],8,240};}
 assert(!btree_node_build_a(fullroot,4096,400,7,14,0,1,0,0,0,0,0,1,fullrows,15));lekey(splitkey,25,3);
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
 assert(!btree_node_build_a(pathleaf,4096,410,7,14,0,0,0,0,0,0,0,1,fullrows,15));AWriteRecord otherrow={k40,pv1,8,24};
 assert(!btree_node_build_a(pathother,4096,411,7,14,0,0,0,0,0,0,0,1,&otherrow,1));AWriteRecord pathbranches[]={{fullkeys[0],ref410,8,8},{k40,ref411,8,8}};
 assert(!btree_node_build_a(pathroot,4096,500,7,14,0,1,1,0,0,0,0,3,pathbranches,2));aw64(pathroot+4096-16,16);checksum_set_a(pathroot,4096);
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
   assert(!btree_node_build_a(child,4096,1000+j,7,14,0,0,0,0,0,0,0,1,many,15));}
  else{AWriteRecord one={fencekeys[j],smallv,26,24};assert(!btree_node_build_a(child,4096,1000+j,7,14,0,0,0,0,0,0,0,1,&one,1));}
 }
 assert(!btree_node_build_a(oldwide,4096,900,7,14,0,1,1,0,0,0,0,96,widebranches,95));aw64(oldwide+4096-16,109);checksum_set_a(oldwide,4096);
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
 assert(!btree_node_build_a(block,sizeof block,300,8,11,0,1,0,1,16,16,0,1,items,2));
 assert(!checksum_a(block,sizeof block));assert(!node_fields_a(&a,block,&n,16,16,1,0,7));
 assert(!record_a(&n,1,&r)&&r.kn==16&&r.vn==16&&!memcmp(r.k,fk1,16)&&!memcmp(r.v,fv1,16));
 u8 child_key[16]={5},child_ptr[8]={6};items[0]=(AWriteRecord){child_key,child_ptr,16,8};
 assert(!btree_node_build_a(block,sizeof block,301,8,11,0,0,1,1,16,16,0,2,items,1));
 assert(!checksum_a(block,sizeof block));assert(!node_fields_a(&a,block,&n,16,16,0,1,7));
 assert(!record_a(&n,0,&r)&&r.vn==8&&!memcmp(r.v,child_ptr,8));
 /* Append a fixed-key OMAP mapping version without touching the backing medium. */
 u8 omapold[4096],omapoutbuf[3][4096],omapkeys[2][16]={{0}},omapvalues[2][16]={{0}},omapoutused[3];AWriteRecord omaprows[2];
 aw64(omapkeys[0],10);aw64(omapkeys[0]+8,5);aw64(omapkeys[1],20);aw64(omapkeys[1]+8,6);
 for(unsigned j=0;j<2;j++){aw32(omapvalues[j],0);aw32(omapvalues[j]+4,4096);aw64(omapvalues[j]+8,100+j*100);omaprows[j]=(AWriteRecord){omapkeys[j],omapvalues[j],16,16};}
 assert(!btree_node_build_a(omapold,4096,50,7,11,0,1,0,1,16,16,16,1,omaprows,2));aw32(omapold+24,APFS_OBJECT_PHYSICAL|2);checksum_set_a(omapold,4096);TreeMap omap_mem={0};omap_mem.refs[0]=50;omap_mem.blocks[0]=omapold;
 io.context=&omap_mem;io.read=core_read_sectors;io.write=core_write_noop;io.flush=core_flush_noop;io.sectors=8192;a.blocks=1024;a.xid=7;u8*omapout[3]={omapoutbuf[0],omapoutbuf[1],omapoutbuf[2]};u64 omapids[3]={51,52,53},omaprefs[3]={51,52,53},omaproot=0;int omapgrew=0;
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
 /* Multiple OMAP versions in one XID must resolve previous staged roots. */
 ApfsTx batch;assert(!tx_begin_a(&batch,&a,12));u8 target_a[4096]={0},target_b[4096]={0};
 aw64(target_a+8,30);aw64(target_a+16,8);aw32(target_a+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(target_a,4096);
 aw64(target_b+8,40);aw64(target_b+16,8);aw32(target_b+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(target_b,4096);
 assert(!tx_stage_a(&batch,APFS_TX_METADATA,300,target_a)&&!tx_stage_a(&batch,APFS_TX_METADATA,301,target_b));
 ApfsOmapInsert inserts[2]={{30,300},{40,301}};u8 batchbuf[6][4096],batchused[6];u8*batchout[6];u64 batchids[6],batchrefs[6];
 for(unsigned j=0;j<6;j++){batchout[j]=batchbuf[j];batchids[j]=51+j;batchrefs[j]=51+j;}
 unsigned batchnodes=0;u64 batchroot=0;
 assert(!tx_stage_omap_mappings_batch_a(&batch,oldomapobj,60,50,8,inserts,2,batchout,batchids,batchrefs,batchused,3,&batchnodes,&batchroot));
 assert(batchroot==54&&batchnodes==1&&batch.count==4&&batch.reserved_count==4&&!batchused[0]&&!batchused[1]&&!batchused[2]&&batchused[3]);
 assert(batch.entry[2].block==54&&batch.entry[3].block==60);
 assert(!checksum_a(batch.entry[2].data,4096)&&!checksum_a(batch.entry[3].data,4096));
 assert(al8(batch.entry[3].data+48)==54);assert(!node_fields_a(&a,batch.entry[2].data,&n,16,16,1,0,7)&&n.n==4);
 int found30=0,found40=0;for(unsigned j=0;j<n.n;j++){assert(!record_a(&n,j,&r));if(al8(r.k)==30&&al8(r.k+8)==8&&al8(r.v+8)==300)found30=1;if(al8(r.k)==40&&al8(r.k+8)==8&&al8(r.v+8)==301)found40=1;}
 assert(found30&&found40);tx_dispose_a(&batch);
 /* Select every OMAP candidate automatically from the IP bitmap/free queue. */
 u8 auto_sm[4096]={0},auto_bitmap[4096]={0};aw64(auto_sm+8,99);aw64(auto_sm+16,7);aw32(auto_sm+24,APFS_OBJECT_EPHEMERAL|5);
 aw32(auto_sm+32,4096);aw32(auto_sm+36,32768);aw32(auto_sm+148,16);aw64(auto_sm+152,16);aw32(auto_sm+160,1);aw32(auto_sm+164,4);
 aw64(auto_sm+168,100);aw64(auto_sm+176,100);aw16(auto_sm+320,1);aw16(auto_sm+322,3);
 aw32(auto_sm+324,2560);aw32(auto_sm+328,2568);aw32(auto_sm+332,2570);aw32(auto_sm+340,2496);
 aw64(auto_sm+2560,7);aw16(auto_sm+2568,0);aw16(auto_sm+2570,0xffff);aw16(auto_sm+2572,2);aw16(auto_sm+2574,3);aw16(auto_sm+2576,0xffff);
 auto_bitmap[0]=1;checksum_set_a(auto_sm,4096);
 ApfsTx auto_batch;assert(!tx_begin_a(&auto_batch,&a,12));assert(!tx_stage_a(&auto_batch,APFS_TX_METADATA,300,target_a)&&!tx_stage_a(&auto_batch,APFS_TX_METADATA,301,target_b));
 u8 auto_batch_buf[6][4096],auto_batch_used[6];u8*auto_batch_out[6];u64 auto_batch_ids[6],auto_batch_refs[6],auto_omap=0,auto_root=0;unsigned auto_used_count=0;
 for(unsigned j=0;j<6;j++)auto_batch_out[j]=auto_batch_buf[j];
 assert(!tx_stage_omap_mappings_batch_ip_a(&auto_batch,oldomapobj,50,auto_sm,4096,auto_bitmap,4096,0,8,inserts,2,
     auto_batch_out,auto_batch_ids,auto_batch_refs,auto_batch_used,3,&auto_used_count,&auto_omap,&auto_root));
 assert(auto_root==107&&auto_omap==110&&auto_used_count==1&&auto_batch.count==4&&auto_batch.reserved_count==2);
 assert(auto_batch_used[3]&&!auto_batch_used[0]&&!auto_batch_used[4]&&!auto_batch_used[5]);
 assert(auto_batch.entry[2].block==107&&auto_batch.entry[3].block==110);
 int has_root_res=0,has_omap_res=0;for(unsigned j=0;j<auto_batch.reserved_count;j++){has_root_res|=auto_batch.reserved[j]==107;has_omap_res|=auto_batch.reserved[j]==110;}
 assert(has_root_res&&has_omap_res);tx_dispose_a(&auto_batch);
 io.context=NULL;io.read=NULL;
 /* Reject overflow and malformed output; never publish a partial node. */
 AWriteRecord huge={k0,v0,8,65535};memset(block,0xa5,sizeof block);
 assert(btree_node_build_a(block,sizeof block,9,1,14,0,1,0,0,0,0,0,1,&huge,1)<0);
 assert(checksum_a(block,sizeof block)<0);
 block[100]^=1;assert(checksum_a(block,sizeof block)<0);
 puts("PASS APFS COW planners, chained volume/container OMAP checkpoint commit and file-metadata primitives");
}
