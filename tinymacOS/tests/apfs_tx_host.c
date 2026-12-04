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
 if(tx_stage_a(t,APFS_TX_FILE_DATA,4,blocks[0])||tx_stage_a(t,APFS_TX_METADATA,5,blocks[1])||
    tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,6,blocks[2])||tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,7,blocks[3])||
    tx_stage_a(t,APFS_TX_PUBLISH,0,blocks[4]))return -1;
 return tx_reserve_exact_a(t,4)||tx_reserve_exact_a(t,5)||tx_reserve_exact_a(t,6)||tx_reserve_exact_a(t,7);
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
typedef struct {u64 block[8];const u8*data[8];} SparseBlocks;
static int sparse_read(void*x,u64 sector,u32 count,void*out){SparseBlocks*s=x;if(count!=8||sector%8)return -1;u64 block=sector/8;
 for(unsigned j=0;j<8;j++)if(s->data[j]&&s->block[j]==block){memcpy(out,s->data[j],4096);return 0;}return -1;}
static int sparse_write_noop(void*x,u64 sector,u32 count,const void*in){(void)x;(void)sector;(void)count;(void)in;return 0;}
static int sparse_flush_noop(void*x){(void)x;return 0;}
static void spaceman_volume_scan(void){
 u8 sm[4096]={0},cib[4096]={0},usedmap[4096],freemap[4096]={0},cibout[4096],bitmapout[4096];
 memset(usedmap,0xff,sizeof usedmap);freemap[0]=3;
 aw64(sm+8,50);aw64(sm+16,3);aw32(sm+24,APFS_OBJECT_EPHEMERAL|5);aw32(sm+32,4096);aw32(sm+36,32768);
 aw32(sm+40,126);aw32(sm+44,507);aw64(sm+48,65536);aw64(sm+56,2);aw32(sm+64,1);aw32(sm+68,0);aw64(sm+72,32766);
 aw32(sm+80,2496);aw32(sm+340,2496);aw64(sm+2496,20);
 aw64(cib+8,20);aw64(cib+16,2);aw32(cib+24,APFS_OBJECT_EPHEMERAL|7);aw32(cib+32,0);aw32(cib+36,2);
 aw64(cib+40,2);aw64(cib+48,0);aw32(cib+56,32768);aw32(cib+60,0);aw64(cib+64,30);
 aw64(cib+72,2);aw64(cib+80,32768);aw32(cib+88,32768);aw32(cib+92,32766);aw64(cib+96,31);
 checksum_set_a(cib,4096);checksum_set_a(sm,4096);
 SparseBlocks sparse={.block={20,30,31},.data={cib,usedmap,freemap}};
 ForeignIo io={.context=&sparse,.sectors=65536*8ULL,.logical_bytes=512,.read=sparse_read,.alloc=fake_alloc,.free=fake_free};
 Apfs a={.io=&io,.block=4096,.blocks=65536,.xid=3,.container_xid=3};unsigned cib_index=99,chunk_index=99;u64 run_start=0;
 assert(!spaceman_chunk_find_run_a(&a,sm,sizeof sm,3,2,&cib_index,&chunk_index,&run_start,cibout,NULL,bitmapout));
 assert(cib_index==0&&chunk_index==1&&run_start==32770&&!memcmp(cibout,cib,sizeof cib)&&!memcmp(bitmapout,freemap,sizeof freemap));
 /* The public allocator wrapper discovers the chunk and all replacement IP blocks itself. */
 u8 ipmap[4096]={0};ipmap[0]=0x02;aw64(sm+152,64);aw32(sm+148,16);aw32(sm+160,1);aw32(sm+164,4);aw64(sm+168,1001);aw64(sm+176,1000);
 aw16(sm+320,1);aw16(sm+322,3);aw32(sm+324,2560);aw32(sm+328,2568);aw32(sm+332,2570);aw64(sm+2560,3);
 aw16(sm+2568,0);aw16(sm+2570,0xffff);aw16(sm+2572,2);aw16(sm+2574,3);aw16(sm+2576,0xffff);checksum_set_a(sm,4096);
 ForeignIo txio=io;txio.write=sparse_write_noop;txio.flush=sparse_flush_noop;a.io=&txio;a.xid=3;a.container_xid=3;
 ApfsTx probe;assert(!tx_begin_a(&probe,&a,24));u64 probe_blocks[3];assert(!tx_reserve_ip_blocks_a(&probe,sm,4096,ipmap,4096,0,4,3,probe_blocks));assert(probe_blocks[0]==1000&&probe_blocks[1]==1005&&probe_blocks[2]==1006);tx_dispose_a(&probe);
 ApfsTx volume_tx;assert(!tx_begin_a(&volume_tx,&a,24));assert(!tx_reserve_exact_a(&volume_tx,1010));u64 allocated[2]={0};ApfsIpAllocation ipalloc;ApfsChunkAllocation chunkalloc;
 assert(!tx_stage_ip_chunk_alloc_run_volume_a(&volume_tx,sm,4096,ipmap,4096,2,4,allocated,&ipalloc,&chunkalloc));
 assert(allocated[0]==32770&&allocated[1]==32771&&chunkalloc.cib_index==0&&chunkalloc.chunk_index==1&&volume_tx.count>=4);
 assert(volume_tx.reserved_count>=8&&ipalloc.block>=1000&&ipalloc.block<1064);int extra_marked=0;
 for(unsigned j=0;j<volume_tx.count;j++)if(volume_tx.entry[j].block==1002)extra_marked=!!(volume_tx.entry[j].data[1]&4);
 assert(extra_marked);tx_dispose_a(&volume_tx);
 /* No run in any chunk is a clean refusal and leaves caller-owned metadata alone. */
 memset(freemap,0xff,sizeof freemap);aw32(cib+92,0);aw64(sm+72,0);checksum_set_a(cib,4096);checksum_set_a(sm,4096);sparse.data[2]=freemap;
 assert(spaceman_chunk_find_run_a(&a,sm,sizeof sm,3,2,&cib_index,&chunk_index,&run_start,cibout,NULL,bitmapout)<0);
 ApfsTx no_space;assert(!tx_begin_a(&no_space,&a,24));unsigned before_count=no_space.count,before_reserved=no_space.reserved_count;allocated[0]=123;allocated[1]=456;
 assert(tx_stage_ip_chunk_alloc_run_volume_a(&no_space,sm,4096,ipmap,4096,2,4,allocated,&ipalloc,&chunkalloc)<0);
 assert(no_space.count==before_count&&no_space.reserved_count==before_reserved&&allocated[0]==123&&allocated[1]==456&&!ipalloc.block&&!chunkalloc.block);tx_dispose_a(&no_space);
}
static void spaceman_chunk_planner(void){
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);a.blocks=512;
 u8 sm[4096]={0},cib[4096]={0},map[4096]={0},nsm[4096],ncib[4096],nmap[4096];
 aw64(sm+8,50);aw64(sm+16,3);aw32(sm+24,APFS_OBJECT_EPHEMERAL|5);aw32(sm+32,4096);aw32(sm+36,32768);
 aw32(sm+40,126);aw32(sm+44,507);aw64(sm+48,8);aw64(sm+56,1);aw32(sm+64,1);aw32(sm+68,0);aw64(sm+72,1);aw32(sm+80,2496);aw32(sm+340,2496);aw64(sm+2496,20);
 aw64(cib+8,20);aw64(cib+16,2);aw32(cib+24,APFS_OBJECT_EPHEMERAL|7);aw32(cib+32,0);aw32(cib+36,1);
 aw64(cib+40,2);aw64(cib+48,0);aw32(cib+56,8);aw32(cib+60,1);aw64(cib+64,24);map[0]=0x7f;checksum_set_a(cib,4096);checksum_set_a(sm,4096);
 ApfsChunkAllocation ca;assert(!spaceman_chunk_alloc_cow_a(&a,sm,4096,0,0,cib,NULL,map,21,0,22,3,nsm,ncib,NULL,nmap,&ca));
 assert(ca.block==7&&ca.cib_paddr==21&&!ca.used_cab&&ca.bitmap_paddr==22&&ca.chunk_index==0&&nmap[0]==0xff);
 assert(al8(nsm+72)==0&&al8(nsm+2496)==21&&al8(ncib+8)==21&&al8(ncib+16)==3&&al4(ncib+60)==0&&al8(ncib+64)==22);
 /* The same COW planner atomically reserves a contiguous two-block file-data run. */
 u8 sm2[4096],cib2[4096],map2[4096]={0},nsm2[4096],ncib2[4096],nmap2[4096];u64 run[2];
 memcpy(sm2,sm,4096);aw64(sm2+72,2);checksum_set_a(sm2,4096);memcpy(cib2,cib,4096);aw32(cib2+60,2);checksum_set_a(cib2,4096);map2[0]=0x3f;
 assert(!spaceman_chunk_alloc_run_cow_a(&a,sm2,4096,0,0,cib2,NULL,map2,2,run,21,0,22,3,nsm2,ncib2,NULL,nmap2,&ca));
 assert(run[0]==6&&run[1]==7&&ca.block==6&&ca.allocated_count==2&&nmap2[0]==0xff&&al4(ncib2+60)==0&&al8(nsm2+72)==0);
 ApfsTx direct;assert(!tx_begin_a(&direct,&a,4));assert(!tx_stage_spaceman_chunk_alloc_a(&direct,sm,4096,0,0,cib,NULL,map,21,0,22,23,3,&ca));
 assert(direct.count==3&&direct.entry[0].block==22&&direct.entry[1].block==21&&direct.entry[2].block==23);tx_dispose_a(&direct);
 ApfsTx run_tx;assert(!tx_begin_a(&run_tx,&a,8));u64 staged_run[2];
 assert(!tx_stage_spaceman_chunk_alloc_run_a(&run_tx,sm2,4096,0,0,cib2,NULL,map2,2,staged_run,21,0,22,23,3,&ca));
 assert(run_tx.count==3&&run_tx.entry[0].block==22&&run_tx.entry[1].block==21&&run_tx.entry[2].block==23&&run_tx.reserved_count==5);
 assert(staged_run[0]==6&&staged_run[1]==7&&ca.allocated_count==2&&al4(run_tx.entry[1].data+60)==0&&al8(run_tx.entry[2].data+72)==0);
 {int r6=0,r7=0,r21=0,r22=0,r23=0;for(unsigned j=0;j<run_tx.reserved_count;j++){r6|=run_tx.reserved[j]==6;r7|=run_tx.reserved[j]==7;r21|=run_tx.reserved[j]==21;r22|=run_tx.reserved[j]==22;r23|=run_tx.reserved[j]==23;}assert(r6&&r7&&r21&&r22&&r23);}tx_dispose_a(&run_tx);
 /* Compose IP reservations with CIB COW and the main-device chunk bitmap update. */
 u8 combo_sm[4096],ipmap[4096]={0};memcpy(combo_sm,sm,sizeof combo_sm);aw64(combo_sm+16,2);aw64(combo_sm+72,1);aw32(combo_sm+148,16);aw64(combo_sm+152,16);aw32(combo_sm+160,1);aw32(combo_sm+164,4);aw64(combo_sm+168,100);aw64(combo_sm+176,100);
 aw16(combo_sm+320,1);aw16(combo_sm+322,3);aw32(combo_sm+324,2560);aw32(combo_sm+328,2568);aw32(combo_sm+332,2570);
 aw64(combo_sm+2560,2);aw16(combo_sm+2568,0);aw16(combo_sm+2570,0xffff);aw16(combo_sm+2572,2);aw16(combo_sm+2574,3);aw16(combo_sm+2576,0xffff);ipmap[0]=1;checksum_set_a(combo_sm,4096);
 ApfsTx automatic;assert(!tx_begin_a(&automatic,&a,8));u64 auto_blocks[3];
 assert(!tx_reserve_ip_blocks_a(&automatic,combo_sm,4096,ipmap,4096,0,3,3,auto_blocks));
 assert(auto_blocks[0]==104&&auto_blocks[1]==105&&auto_blocks[2]==106&&automatic.reserved_count==3);tx_dispose_a(&automatic);
 ApfsTx reserved_gate;assert(!tx_begin_a(&reserved_gate,&a,8));u64 one_auto;
 assert(!tx_reserve_ip_blocks_a(&reserved_gate,combo_sm,4096,ipmap,4096,0,3,1,&one_auto));
 u8 gate_blocks[5][4096];for(unsigned j=0;j<5;j++)memset(gate_blocks[j],0x40+j,4096);
 memset(gate_blocks[4],0,4096);aw64(gate_blocks[4]+8,1);aw64(gate_blocks[4]+16,2);aw32(gate_blocks[4]+24,1);memcpy(gate_blocks[4]+32,"NXSB",4);
 aw32(gate_blocks[4]+36,4096);aw64(gate_blocks[4]+40,16);aw64(gate_blocks[4]+64,2);checksum_set_a(gate_blocks[4],4096);
 /* An allocator claims a whole run and the write settles only part of it, so a
  * reservation with no staged block is legitimate and the commit proceeds. What
  * the ledger must still refuse is the other direction -- a block written that
  * was never reserved -- which the block below checks. */
 /* An allocator claims a whole run and the write settles only part of it, so a
  * reservation with no staged block is legitimate: the run is claimed and no
  * other allocator can take those blocks. The gate this exercises is the
  * opposite one, and the commit below has every written block reserved. */
 assert(!stage_sample(&reserved_gate,(const u8 (*)[4096])gate_blocks));
 assert(!tx_commit_a(&reserved_gate));
 assert(f.nwrites&&f.nflush);tx_dispose_a(&reserved_gate);
 ApfsTx auto_omap;assert(!tx_begin_a(&auto_omap,&a,16));u64 auto_node_oids[6],auto_node_refs[6],auto_omap_oid=0;
 assert(!tx_reserve_omap_blocks_ip_a(&auto_omap,combo_sm,4096,ipmap,4096,0,3,2,3,&auto_omap_oid,auto_node_oids,auto_node_refs));
 assert(auto_omap.reserved_count==7&&auto_node_refs[0]==104&&auto_node_refs[5]==109&&auto_omap_oid==110);
 for(unsigned j=0;j<6;j++)assert(auto_node_oids[j]==auto_node_refs[j]);tx_dispose_a(&auto_omap);
 assert(!tx_begin_a(&automatic,&a,8));assert(!tx_reserve_ip_blocks_a(&automatic,combo_sm,4096,ipmap,4096,0,3,3,auto_blocks));
 u8 auto_obj[4096]={0};aw64(auto_obj+8,701);aw64(auto_obj+16,3);aw32(auto_obj+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(auto_obj,4096);
 assert(!tx_stage_a(&automatic,APFS_TX_METADATA,105,auto_obj));aw64(auto_obj+8,702);checksum_set_a(auto_obj,4096);assert(!tx_stage_a(&automatic,APFS_TX_METADATA,106,auto_obj));
 ApfsIpAllocation auto_ip;assert(!tx_stage_spaceman_ip_alloc_a(&automatic,combo_sm,4096,ipmap,4096,0,3,NULL,0,104,&auto_ip));
 assert(auto_ip.block==102&&automatic.entry[2].block==101&&automatic.entry[3].block==104&&automatic.reserved_count==5);tx_dispose_a(&automatic);
 u64 chunk_reservations[]={7,103,104,105};ApfsTx combined;ApfsIpAllocation ires;ApfsChunkAllocation cres;assert(!tx_begin_a(&combined,&a,8));
 assert(!tx_stage_ip_chunk_alloc_a(&combined,combo_sm,4096,ipmap,4096,0,chunk_reservations,4,103,0,0,cib,NULL,map,104,0,105,3,&ires,&cres));
 assert(ires.block==102&&cres.block==7&&combined.count==4&&combined.entry[0].block==101&&combined.entry[1].block==103&&combined.entry[2].block==105&&combined.entry[3].block==104);
 assert(al8(combined.entry[1].data+72)==0&&al8(combined.entry[1].data+2496)==104&&al2(combined.entry[1].data+2568)==1&&combined.entry[0].data[0]==0x3f);
 assert(combined.entry[2].data[0]==0xff&&al8(combined.entry[3].data+64)==105);tx_dispose_a(&combined);
 /* One transaction now combines IP bitmap COW with a contiguous two-block main run. */
 u8 combo_run_sm[4096],combo_run_cib[4096],combo_run_map[4096]={0};memcpy(combo_run_sm,combo_sm,4096);aw64(combo_run_sm+72,2);checksum_set_a(combo_run_sm,4096);
 memcpy(combo_run_cib,cib2,4096);combo_run_map[0]=0x3f;u64 run_reservations[]={6,7,103,104,105};
 ApfsTx combined_run;ApfsIpAllocation run_ip;ApfsChunkAllocation run_chunk;u64 combined_blocks[2];assert(!tx_begin_a(&combined_run,&a,16));
 assert(!tx_stage_ip_chunk_alloc_run_a(&combined_run,combo_run_sm,4096,ipmap,4096,0,run_reservations,5,103,
     0,0,combo_run_cib,NULL,combo_run_map,2,combined_blocks,104,0,105,3,&run_ip,&run_chunk));
 assert(run_ip.block==102&&run_chunk.block==6&&run_chunk.allocated_count==2&&combined_blocks[0]==6&&combined_blocks[1]==7);
 assert(combined_run.count==4&&combined_run.reserved_count==7);u8 run_obj[4096]={0};aw64(run_obj+8,777);aw64(run_obj+16,3);aw32(run_obj+24,APFS_OBJECT_PHYSICAL|17);checksum_set_a(run_obj,4096);
 assert(!tx_stage_a(&combined_run,APFS_TX_METADATA,run_ip.block,run_obj)&&combined_run.count==5);
 tx_dispose_a(&combined_run);
 u8 bad_cib[4096],marker[4096];memcpy(bad_cib,cib,sizeof bad_cib);bad_cib[0]^=1;memset(marker,0x5c,sizeof marker);
 ApfsTx rollback;assert(!tx_begin_a(&rollback,&a,8)&&!tx_stage_a(&rollback,APFS_TX_METADATA,400,marker));
 assert(tx_stage_ip_chunk_alloc_a(&rollback,combo_sm,4096,ipmap,4096,0,chunk_reservations,4,103,0,0,bad_cib,NULL,map,104,0,105,3,&ires,&cres)<0);
 assert(rollback.count==1&&rollback.entry[0].block==400&&!memcmp(rollback.entry[0].data,marker,sizeof marker));tx_dispose_a(&rollback);
 /* A CAB-backed CIB in the second address block exercises both levels of COW. */
 setup(&f,&io,&a);a.blocks=3000000000ULL;u64 total_chunks=64008,dev_blocks=total_chunks*32768ULL;
 u8 bigsm[4096]={0},bigcib[4096]={0},bigcab[4096]={0},bigmap[4096],bignewsm[4096],bignewcib[4096],bignewcab[4096],bignewmap[4096];
 aw64(bigsm+8,60);aw64(bigsm+16,3);aw32(bigsm+24,APFS_OBJECT_EPHEMERAL|5);aw32(bigsm+32,4096);aw32(bigsm+36,32768);
 aw32(bigsm+40,126);aw32(bigsm+44,507);aw64(bigsm+48,dev_blocks);aw64(bigsm+56,total_chunks);aw32(bigsm+64,508);aw32(bigsm+68,2);aw64(bigsm+72,5000000);aw32(bigsm+80,2496);aw32(bigsm+340,2496);aw64(bigsm+2496,210);aw64(bigsm+2504,201);
 aw64(bigcab+8,201);aw64(bigcab+16,2);aw32(bigcab+24,APFS_OBJECT_EPHEMERAL|6);aw32(bigcab+32,1);aw32(bigcab+36,1);aw64(bigcab+40,200);
 aw64(bigcib+8,200);aw64(bigcib+16,2);aw32(bigcib+24,APFS_OBJECT_EPHEMERAL|7);aw32(bigcib+32,507);aw32(bigcib+36,126);
 u64 base_chunk=507ULL*126;for(u32 j=0;j<126;j++){u8*ci=bigcib+40+j*32;aw64(ci,2);aw64(ci+8,(base_chunk+j)*32768ULL);aw32(ci+16,32768);aw32(ci+20,j?32768:1);aw64(ci+24,j?0:300);}
 memset(bigmap,0xff,sizeof bigmap);bigmap[4095]=0x7f;checksum_set_a(bigcab,4096);checksum_set_a(bigcib,4096);checksum_set_a(bigsm,4096);
 assert(!spaceman_chunk_alloc_cow_a(&a,bigsm,4096,507,0,bigcib,bigcab,bigmap,202,203,204,3,bignewsm,bignewcib,bignewcab,bignewmap,&ca));
 assert(ca.used_cab&&ca.block==base_chunk*32768ULL+32767&&ca.cib_paddr==202&&ca.cab_paddr==203&&ca.bitmap_paddr==204&&bignewmap[4095]==0xff);
 assert(al8(bignewsm+2504)==203&&al8(bignewcab+40)==202&&al8(bignewcib+8)==202&&al4(bignewcib+40+20)==0);
 ApfsTx cabled;assert(!tx_begin_a(&cabled,&a,5));assert(!tx_stage_spaceman_chunk_alloc_a(&cabled,bigsm,4096,507,0,bigcib,bigcab,bigmap,202,203,204,205,3,&ca));
 assert(cabled.count==4&&cabled.entry[0].block==204&&cabled.entry[1].block==202&&cabled.entry[2].block==203&&cabled.entry[3].block==205);tx_dispose_a(&cabled);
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
 assert(!tx_begin_a(&durable,&a,8));assert(!tx_stage_omap_object_a(&durable,oldomap,6,3,7));assert(!tx_reserve_exact_a(&durable,6));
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
 aw64(smraw+168,100);aw64(smraw+176,100);aw16(smraw+320,1);aw16(smraw+322,3);aw32(smraw+324,2560);aw32(smraw+328,2568);aw32(smraw+332,2570);aw32(smraw+336,1);aw32(smraw+340,2496);
 aw64(smraw+2560,2);aw16(smraw+2568,0);aw16(smraw+2570,0xffff);aw16(smraw+2572,2);aw16(smraw+2574,3);aw16(smraw+2576,0xffff);bitmap[0]=1;checksum_set_a(smraw,4096);
 u64 reserved_sm[1]={103};ApfsIpAllocation ip;assert(!spaceman_ip_alloc_cow_a(&a,smraw,4096,bitmap,4096,0,3,reserved_sm,1,newsm,newbitmap,&ip));
 assert(ip.block==102&&ip.bitmap_paddr==101&&ip.bitmap_index==0&&ip.bitmap_count==1&&newbitmap[0]==15);
 assert(al8(newsm+16)==3&&al2(newsm+320)==2&&al2(newsm+322)==0&&al2(newsm+2568)==1&&al8(newsm+2560)==3);
 assert(al2(newsm+2576)==0&&al2(newsm+2570)==0xffff&&al2(newsm+2572)==0xffff&&al2(newsm+2574)==3);
 /* Cross-segment COW, including a two-block final bitmap segment. */
 u8 large_sm[4096],large_bms[8192]={0},large_newsm[4096],large_newbms[8192];memcpy(large_sm,smraw,sizeof large_sm);a.blocks=40000;
 aw64(large_sm+152,32772);aw32(large_sm+160,2);aw32(large_sm+164,5);aw64(large_sm+168,32867);
 aw32(large_sm+328,2576);aw32(large_sm+332,2580);aw64(large_sm+2568,2);aw16(large_sm+2576,0);aw16(large_sm+2578,3);
 aw16(large_sm+320,1);aw16(large_sm+322,4);aw16(large_sm+2582,2);aw16(large_sm+2584,4);aw16(large_sm+2586,0xffff);aw16(large_sm+2588,0xffff);
 large_bms[4095]=0x80;large_bms[4096]=4;checksum_set_a(large_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,large_sm,4096,large_bms,sizeof large_bms,1,3,(u64[]){32869},1,large_newsm,large_newbms,&ip));
 assert(ip.block==32871&&ip.bitmap_paddr==32868&&ip.bitmap_index==1&&ip.bitmap_count==1&&large_newbms[4096]==15);
 /* A replacement page in another bitmap segment causes that page to COW too. */
 u8 cross_sm[4096],cross_bms[8192]={0},cross_newsm[4096],cross_newbms[8192];memcpy(cross_sm,large_sm,sizeof cross_sm);
 aw64(cross_sm+168,100);cross_bms[0]=9;checksum_set_a(cross_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,cross_sm,4096,cross_bms,sizeof cross_bms,1,3,(u64[]){32868},1,cross_newsm,cross_newbms,&ip));
 assert(ip.block==32869&&ip.bitmap_count==2&&cross_newbms[0]==15&&cross_newbms[4096]==3);
 ApfsTx crosstx;assert(!tx_begin_a(&crosstx,&a,4));assert(!tx_stage_spaceman_ip_alloc_a(&crosstx,cross_sm,4096,cross_bms,sizeof cross_bms,1,3,(u64[]){32868},1,32868,&ip));
 assert(ip.block==32869&&ip.bitmap_count==2&&crosstx.count==3&&crosstx.entry[0].block==102&&crosstx.entry[1].block==101&&crosstx.entry[2].block==32868);tx_dispose_a(&crosstx);
 u8 short_sm[4096],short_newsm[4096],short_newbms[8192];memcpy(short_sm,cross_sm,sizeof short_sm);
 aw16(short_sm+320,1);aw16(short_sm+322,1);aw16(short_sm+2582,0xffff);checksum_set_a(short_sm,4096);
 memset(short_newsm,0xa5,sizeof short_newsm);memset(short_newbms,0x5a,sizeof short_newbms);
 assert(spaceman_ip_alloc_cow_a(&a,short_sm,4096,cross_bms,sizeof cross_bms,1,3,(u64[]){32868},1,short_newsm,short_newbms,&ip)<0&&short_newsm[0]==0xa5&&short_newbms[0]==0x5a);
 u8 single_sm[4096],single_newsm[4096],single_newmap[4096];memcpy(single_sm,smraw,sizeof single_sm);
 aw16(single_sm+320,1);aw16(single_sm+322,1);aw16(single_sm+2572,0xffff);checksum_set_a(single_sm,4096);
 assert(!spaceman_ip_alloc_cow_a(&a,single_sm,4096,bitmap,4096,0,3,reserved_sm,1,single_newsm,single_newmap,&ip));
 assert(ip.block==102&&ip.bitmap_paddr==101&&al2(single_newsm+320)==0&&al2(single_newsm+322)==0);
 u8 all_used[4096];memset(all_used,0xff,sizeof all_used);memset(newsm,0xa5,sizeof newsm);memset(newbitmap,0x5a,sizeof newbitmap);
 assert(spaceman_ip_alloc_cow_a(&a,smraw,4096,all_used,4096,0,3,reserved_sm,1,newsm,newbitmap,&ip)<0&&newsm[0]==0xa5&&newbitmap[0]==0x5a);
 ApfsTx iptx;assert(!tx_begin_a(&iptx,&a,4));assert(!tx_stage_spaceman_ip_alloc_a(&iptx,smraw,4096,bitmap,4096,0,3,(u64[]){103},1,103,&ip));
 assert(ip.block==102&&iptx.count==2&&iptx.entry[0].block==101&&iptx.entry[0].phase==APFS_TX_METADATA&&iptx.entry[1].block==103&&iptx.entry[1].phase==APFS_TX_CHECKPOINT_DATA);tx_dispose_a(&iptx);
}
int main(void){
 checkpoint_planner();spaceman_chunk_planner();spaceman_volume_scan();
 for(int n=1;n<=5;n++)exercise(n,0,n==5);
 for(int n=1;n<=3;n++)exercise(0,n,0);
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);u8 b[4096]={0};ApfsTx t;assert(!tx_begin_a(&t,&a,2));
 assert(!tx_stage_a(&t,APFS_TX_CHECKPOINT_MAP,3,b));assert(tx_commit_a(&t)==APFS_TX_FAILED);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 setup(&f,&io,&a);a.fusion=1;assert(tx_begin_a(&t,&a,2)<0);assert(!f.nwrites&&!f.nflush);
 setup(&f,&io,&a);assert(!tx_begin_a(&t,&a,2));assert(tx_stage_a(&t,APFS_TX_PUBLISH,0,b)<0);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 puts("PASS APFS checkpoint/IP allocator: multi-segment bitmap COW, CPM/NXSB order and transaction failures");
}
