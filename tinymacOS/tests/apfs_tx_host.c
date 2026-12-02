/* APFS staged-write ordering and failure injection on a disposable memory disk. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
typedef struct {u8 disk[16*4096];u64 written[16];unsigned nwrites,nflush;int fail_write,fail_flush,partial;} Fake;
static int fake_write(void*x,u64 at,u32 count,const void*p){
 Fake*f=x;unsigned call=++f->nwrites;u64 off=at*512,n=(u64)count*512;assert(off+n<=sizeof f->disk);f->written[call-1]=at;
 if(f->fail_write==(int)call){if(f->partial)memcpy(f->disk+off,p,n/2);return -1;}memcpy(f->disk+off,p,n);return 0;
}
static int fake_flush(void*x){Fake*f=x;return ++f->nflush==f->fail_flush?-1:0;}
static int fake_read(void*x,u64 at,u32 count,void*p){Fake*f=x;u64 off=at*512,n=(u64)count*512;if(off+n>sizeof f->disk)return -1;memcpy(p,f->disk+off,n);return 0;}
static void*fake_alloc(void*x,size_t n){(void)x;return malloc(n);}
static void fake_free(void*x,void*p){(void)x;free(p);}
static int stage_sample(ApfsTx*t,const u8 blocks[5][4096]){
 return tx_stage_a(t,APFS_TX_FILE_DATA,4,blocks[0])||tx_stage_a(t,APFS_TX_METADATA,5,blocks[1])||
  tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,6,blocks[2])||tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,7,blocks[3])||
  tx_stage_a(t,APFS_TX_PUBLISH,0,blocks[4]);
}
static void setup(Fake*f,ForeignIo*io,Apfs*a){memset(f,0,sizeof *f);memset(f->disk,0x19,4096);memset(f->disk+4096,0x2a,4096);
 *io=(ForeignIo){.context=f,.sectors=16*8,.logical_bytes=512,.read=fake_read,.write=fake_write,.flush=fake_flush,.alloc=fake_alloc,.free=fake_free};
 *a=(Apfs){.io=io,.block=4096,.blocks=16,.xid=1,.container_xid=1};}
static void exercise(int fw,int ff,int partial){
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);f.fail_write=fw;f.fail_flush=ff;f.partial=partial;
 u8 payload[5][4096];for(unsigned j=0;j<5;j++)memset(payload[j],0x40+j,4096);
 memset(payload[4],0,4096);aw64(payload[4]+8,1);aw64(payload[4]+16,2);aw32(payload[4]+24,1);memcpy(payload[4]+32,"NXSB",4);aw32(payload[4]+36,4096);aw64(payload[4]+40,16);aw64(payload[4]+64,2);checksum_set_a(payload[4],4096);
 ApfsTx t;assert(!tx_begin_a(&t,&a,8));assert(!stage_sample(&t,payload));int result=tx_commit_a(&t);
 if(fw||ff){if(fw==5||ff==3)assert(result==APFS_TX_UNCERTAIN);else assert(result==APFS_TX_FAILED);}
 else{assert(!result&&t.committed);assert(f.nwrites==5&&f.nflush==3);assert(f.written[0]==32&&f.written[1]==40&&f.written[2]==48&&f.written[3]==56&&f.written[4]==0);assert(!memcmp(f.disk,payload[4],4096));}
 if((fw&&fw<5)||(ff&&ff<3))assert(f.disk[0]==0x19);assert(f.disk[4096]==0x2a);
 if(fw==5&&partial)assert(memcmp(f.disk,payload[4],4096)!=0);
 if(ff==3)assert(!memcmp(f.disk,payload[4],4096));
 tx_dispose_a(&t);
}
static void checkpoint_planner(void){
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);unsigned maps=0;assert(!checkpoint_map_blocks_a(&a,203,&maps)&&maps==3);
 ApfsCheckpointMapping entries[2]={{.type=APFS_OBJECT_EPHEMERAL|5,.subtype=0,.size=4096,.oid=8,.paddr=4},
  {.type=APFS_OBJECT_EPHEMERAL|3,.subtype=14,.size=4096,.oid=9,.paddr=5}};u8 page[4096];
 assert(!checkpoint_map_build_a(&a,7,2,entries,2,1,page));assert(!checksum_a(page,4096));assert(al8(page+8)==7&&al8(page+16)==2&&al4(page+32)==1&&al4(page+36)==2);
 assert(al8(page+40+32)==4&&al8(page+80+32)==5);
 assert(!checkpoint_map_build_a(&a,7,2,entries,2,0,page)&&al4(page+32)==0);entries[1].oid=entries[0].oid;assert(checkpoint_map_build_a(&a,7,2,entries,2,1,page)<0);
 ApfsCheckpointPlan plan;assert(!checkpoint_plan_a(&a,8,6,1,16,12,3,2,4,&plan));
 assert(plan.desc_start==6&&plan.desc_next==1&&plan.desc_len==3&&plan.data_start==12&&plan.data_next==0&&plan.data_len==4);
 assert(checkpoint_plan_a(&a,8,6,6,16,12,3,2,4,&plan)<0);
 ApfsCheckpointMapping staged[2]={{.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=51,.paddr=4},
  {.type=APFS_OBJECT_EPHEMERAL|3,.subtype=14,.size=4096,.oid=52,.paddr=5}};
 ApfsCheckpointPlan wrap={.desc_start=7,.desc_next=1,.desc_len=2};ApfsTx tx;assert(!tx_begin_a(&tx,&a,4));
 assert(!tx_stage_checkpoint_maps_a(&tx,&wrap,2,8,3,staged,2));assert(tx.count==1&&tx.entry[0].block==9&&tx.entry[0].phase==APFS_TX_CHECKPOINT_MAP);
 assert(!checksum_a(tx.entry[0].data,4096)&&al4(tx.entry[0].data+32)==1);tx_dispose_a(&tx);
 /* Build a new NXSB publication record only after ring extents are planned. */
 u8 oldnx[4096]={0},newnx[4096];aw64(oldnx+8,1);aw64(oldnx+16,2);aw32(oldnx+24,1);memcpy(oldnx+32,"NXSB",4);
 aw32(oldnx+36,4096);aw64(oldnx+40,16);aw32(oldnx+104,8);aw32(oldnx+108,4);aw64(oldnx+112,2);aw64(oldnx+120,8);
 aw32(oldnx+128,6);aw32(oldnx+132,3);aw32(oldnx+136,2);aw32(oldnx+140,2);aw32(oldnx+144,0);aw32(oldnx+148,2);aw64(oldnx+152,99);aw64(oldnx+160,5);checksum_set_a(oldnx,4096);
 ApfsCheckpointPlan publish={.desc_start=6,.desc_next=0,.desc_len=2,.data_start=3,.data_next=0,.data_len=1};
 assert(!checkpoint_superblock_build_a(&a,oldnx,newnx,3,6,99,&publish));assert(!checksum_a(newnx,4096));
 assert(al8(newnx+16)==3&&al4(newnx+128)==0&&al4(newnx+136)==6&&al8(newnx+160)==6);
 /* Stage and commit fresh metadata/data, CPM, descriptor NXSB, then block 0. */
 ApfsTx durable;u8 oldomap[4096]={0},newomap[4096],sm_page[4096];aw64(oldomap+8,5);aw64(oldomap+16,2);
 aw32(oldomap+24,APFS_OBJECT_PHYSICAL|11);aw32(oldomap+40,APFS_OBJECT_PHYSICAL|2);aw64(oldomap+48,4);checksum_set_a(oldomap,4096);
 assert(!omap_object_build_a(&a,oldomap,newomap,6,3,7));assert(al8(newomap+8)==6&&al8(newomap+16)==3&&al8(newomap+48)==7);
 assert(!tx_begin_a(&durable,&a,8));assert(!tx_stage_omap_object_a(&durable,oldomap,6,3,7));
 memset(sm_page,0,4096);aw64(sm_page+8,99);aw64(sm_page+16,3);aw32(sm_page+24,APFS_OBJECT_EPHEMERAL|5);checksum_set_a(sm_page,4096);
 assert(!tx_stage_a(&durable,APFS_TX_CHECKPOINT_DATA,13,sm_page));
 ApfsCheckpointMapping new_sm={.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=99,.paddr=13};
 assert(!tx_stage_checkpoint_maps_a(&durable,&publish,2,8,3,&new_sm,1));
 assert(!tx_stage_checkpoint_superblocks_a(&durable,oldnx,&publish,2,8,3,6,99));
 assert(!tx_commit_a(&durable));assert(f.nwrites==5&&f.nflush==3);
 assert(f.written[0]==48&&f.written[1]==104&&f.written[2]==64&&f.written[3]==72&&f.written[4]==0);
 assert(!memcmp(f.disk,newnx,4096)&&!memcmp(f.disk+6*4096,newomap,4096));tx_dispose_a(&durable);
 /* End-to-end read of one contiguous descriptor map and its ephemeral SM. */
 memset(f.disk,0,sizeof f.disk);a.xid=2;u8 nx[4096]={0};aw64(nx+16,2);aw32(nx+36,4096);aw64(nx+40,16);aw32(nx+104,8);aw32(nx+108,4);
 aw64(nx+112,2);aw64(nx+120,8);aw32(nx+136,2);aw32(nx+140,2);aw64(nx+152,99);
 u8*sm=f.disk+8*4096;aw64(sm+8,99);aw64(sm+16,2);aw32(sm+24,APFS_OBJECT_EPHEMERAL|5);checksum_set_a(sm,4096);
 ApfsCheckpointMapping m={.type=APFS_OBJECT_EPHEMERAL|5,.size=4096,.oid=99,.paddr=8};assert(!checkpoint_map_build_a(&a,4,2,&m,1,1,page));memcpy(f.disk+4*4096,page,4096);
 u64 sm_paddr=0;u32 sm_bytes=0;assert(!checkpoint_spaceman_a(&a,nx,&sm_paddr,&sm_bytes)&&sm_paddr==8&&sm_bytes==4096);
 f.disk[4*4096+80]^=1;assert(checkpoint_spaceman_a(&a,nx,&sm_paddr,&sm_bytes)<0);f.disk[4*4096+80]^=1;
 aw32(nx+104,0x80000008u);assert(checkpoint_spaceman_a(&a,nx,&sm_paddr,&sm_bytes)<0);
 /* IP metadata allocator COWs the bitmap slot and ephemeral Spaceman copy. */
 setup(&f,&io,&a);a.blocks=512;u8 smraw[4096]={0},bitmap[4096]={0},newsm[4096],newbitmap[4096];
 aw64(smraw+8,99);aw64(smraw+16,2);aw32(smraw+24,APFS_OBJECT_EPHEMERAL|5);aw32(smraw+32,4096);aw32(smraw+36,32768);aw32(smraw+148,16);aw64(smraw+152,16);aw32(smraw+160,1);aw32(smraw+164,4);
 aw64(smraw+168,100);aw64(smraw+176,100);aw16(smraw+296,1);aw16(smraw+298,3);aw32(smraw+300,2560);aw32(smraw+304,2568);aw32(smraw+308,2570);aw32(smraw+312,1);aw32(smraw+316,2496);
 aw64(smraw+2560,2);aw16(smraw+2568,0);aw16(smraw+2570,0xffff);aw16(smraw+2572,2);aw16(smraw+2574,3);aw16(smraw+2576,0xffff);bitmap[0]=1;checksum_set_a(smraw,4096);
 ApfsIpAllocation ip;assert(!spaceman_ip_alloc_cow_a(&a,smraw,4096,bitmap,4096,0,3,103,newsm,newbitmap,&ip));
 assert(ip.block==102&&ip.bitmap_paddr==101&&ip.bitmap_index==0&&ip.bitmap_count==1&&newbitmap[0]==15);
 assert(al8(newsm+16)==3&&al2(newsm+296)==2&&al2(newsm+298)==0&&al2(newsm+2568)==1&&al8(newsm+2560)==3);
 assert(al2(newsm+2576)==0&&al2(newsm+2570)==0xffff&&al2(newsm+2572)==0xffff&&al2(newsm+2574)==3);
 /* Cross-segment COW, including a two-block final bitmap segment. */
 u8 large_sm[4096],large_bms[8192]={0},large_newsm[4096],large_newbms[8192];memcpy(large_sm,smraw,sizeof large_sm);a.blocks=40000;
 aw64(large_sm+152,32772);aw32(large_sm+160,2);aw32(large_sm+164,5);aw64(large_sm+168,32867);
 aw32(large_sm+304,2576);aw32(large_sm+308,2580);aw64(large_sm+2568,2);aw16(large_sm+2576,0);aw16(large_sm+2578,3);
 aw16(large_sm+296,1);aw16(large_sm+298,4);aw16(large_sm+2582,2);aw16(large_sm+2584,4);aw16(large_sm+2586,0xffff);aw16(large_sm+2588,0xffff);
 large_bms[4095]=0x80;large_bms[4096]=4;checksum_set_a(large_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,large_sm,4096,large_bms,sizeof large_bms,1,3,32869,large_newsm,large_newbms,&ip));
 assert(ip.block==32871&&ip.bitmap_paddr==32868&&ip.bitmap_index==1&&ip.bitmap_count==1&&large_newbms[4096]==15);
 /* A replacement page in another bitmap segment causes that page to COW too. */
 u8 cross_sm[4096],cross_bms[8192]={0},cross_newsm[4096],cross_newbms[8192];memcpy(cross_sm,large_sm,sizeof cross_sm);
 aw64(cross_sm+168,100);cross_bms[0]=9;checksum_set_a(cross_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,cross_sm,4096,cross_bms,sizeof cross_bms,1,3,32868,cross_newsm,cross_newbms,&ip));
 assert(ip.block==32869&&ip.bitmap_count==2&&cross_newbms[0]==15&&cross_newbms[4096]==3);
 ApfsTx crosstx;assert(!tx_begin_a(&crosstx,&a,4));assert(!tx_stage_spaceman_ip_alloc_a(&crosstx,cross_sm,4096,cross_bms,sizeof cross_bms,1,3,32868,&ip));
 assert(ip.block==32869&&ip.bitmap_count==2&&crosstx.count==3&&crosstx.entry[0].block==102&&crosstx.entry[1].block==101&&crosstx.entry[2].block==32868);tx_dispose_a(&crosstx);
 u8 short_sm[4096],short_newsm[4096],short_newbms[8192];memcpy(short_sm,cross_sm,sizeof short_sm);
 aw16(short_sm+296,1);aw16(short_sm+298,1);aw16(short_sm+2582,0xffff);checksum_set_a(short_sm,4096);
 memset(short_newsm,0xa5,sizeof short_newsm);memset(short_newbms,0x5a,sizeof short_newbms);
 assert(spaceman_ip_alloc_cow_a(&a,short_sm,4096,cross_bms,sizeof cross_bms,1,3,32868,short_newsm,short_newbms,&ip)<0&&short_newsm[0]==0xa5&&short_newbms[0]==0x5a);
 u8 single_sm[4096],single_newsm[4096],single_newmap[4096];memcpy(single_sm,smraw,sizeof single_sm);
 aw16(single_sm+296,1);aw16(single_sm+298,1);aw16(single_sm+2572,0xffff);checksum_set_a(single_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,single_sm,4096,bitmap,4096,0,3,103,single_newsm,single_newmap,&ip));
 assert(ip.block==102&&ip.bitmap_paddr==101&&al2(single_newsm+296)==0&&al2(single_newsm+298)==0);
 u8 all_used[4096];memset(all_used,0xff,sizeof all_used);memset(newsm,0xa5,sizeof newsm);memset(newbitmap,0x5a,sizeof newbitmap);
 assert(spaceman_ip_alloc_cow_a(&a,smraw,4096,all_used,4096,0,3,103,newsm,newbitmap,&ip)<0&&newsm[0]==0xa5&&newbitmap[0]==0x5a);
 ApfsTx iptx;assert(!tx_begin_a(&iptx,&a,4));assert(!tx_stage_spaceman_ip_alloc_a(&iptx,smraw,4096,bitmap,4096,0,3,103,&ip));
 assert(ip.block==102&&iptx.count==2&&iptx.entry[0].block==101&&iptx.entry[0].phase==APFS_TX_METADATA&&iptx.entry[1].block==103&&iptx.entry[1].phase==APFS_TX_CHECKPOINT_DATA);tx_dispose_a(&iptx);
}
int main(void){
 checkpoint_planner();
 for(int n=1;n<=5;n++)exercise(n,0,n==5);
 for(int n=1;n<=3;n++)exercise(0,n,0);
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);u8 b[4096]={0};ApfsTx t;assert(!tx_begin_a(&t,&a,2));
 assert(!tx_stage_a(&t,APFS_TX_CHECKPOINT_MAP,3,b));assert(tx_commit_a(&t)==APFS_TX_FAILED);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 setup(&f,&io,&a);a.fusion=1;assert(tx_begin_a(&t,&a,2)<0);assert(!f.nwrites&&!f.nflush);
 setup(&f,&io,&a);assert(!tx_begin_a(&t,&a,2));assert(tx_stage_a(&t,APFS_TX_PUBLISH,0,b)<0);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 puts("PASS APFS checkpoint/IP allocator: multi-segment bitmap COW, CPM/NXSB order and transaction failures");
}
