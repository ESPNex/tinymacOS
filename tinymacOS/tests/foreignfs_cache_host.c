/* M8.3 regression: bounded opt-in metadata cache on immutable sources.
 * Uncached readers MUST still observe a subsequently corrupt FAT. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "foreignfs.h"
static u8*image;static size_t bytes;static unsigned reads,data_reads;static size_t biggest;static int fail;static u64 fault_at=~0ull;
static u8 pattern(u64 at){return (u8)((at*17+23)^(at>>9)^(at>>17));}
static void p16(u8*p,unsigned n){p[0]=n;p[1]=n>>8;}static void p32(u8*p,u32 n){for(unsigned j=0;j<4;j++)p[j]=n>>(8*j);}
static int source(void*x,u64 at,void*out,size_t n){(void)x;if(fail||at>bytes||n>bytes-at||(at<=fault_at&&n>fault_at-at))return -1;reads++;if(at>=22*512){data_reads++;biggest=MAX(biggest,n);}memcpy(out,image+at,n);return 0;}
static ForeignFs fs;
int main(void){
 bytes=5022*512;image=calloc(1,bytes);assert(image);p16(image+11,512);image[13]=1;p16(image+14,1);image[16]=1;p16(image+17,16);p16(image+19,5022);p16(image+22,20);image[510]=85;image[511]=170;
 p16(image+512,0xfff8);p16(image+514,0xffff);for(unsigned c=2;c<=2001;c++)p16(image+512+2*c,c==2001?0xffff:c+1);
 u8*entry=image+21*512;memcpy(entry,"PROOF   BIN",11);entry[11]=32;p16(entry+26,2);p32(entry+28,2000*512);
 for(size_t j=22*512;j<bytes;j++)image[j]=pattern(j-22*512);
 FvNode root,node;u8 out[9];assert(!fv_mount(&fs,NULL,bytes,source)&&!fv_root(&fs,&root)&&!fv_lookup(&fs,&root,"PROOF.BIN",&node));assert(fs.type==FS_FAT16);
 reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9);unsigned uncached=reads;for(unsigned j=0;j<9;j++)assert(out[j]==pattern(node.size-9+j));
 fv_immutable_cache(&fs);reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9);unsigned cached=reads;assert(cached<uncached/8);
 for(unsigned j=0;j<9;j++)assert(out[j]==pattern(node.size-9+j));
 reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9&&reads==1); /* warm retained chain */
 assert(fv_read(&fs,&node,0,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==pattern(j));
 assert(fv_read(&fs,&node,512,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==pattern(512+j));
 /* Remount drops the opt-in cache. Default mode sees changed metadata. */
 assert(!fv_mount(&fs,NULL,bytes,source)&&!fs.immutable_cache&&!fs.fat_cached[0]&&!fs.fat_cached[1]);p16(image+512+2*3,3);assert(fv_read(&fs,&node,10000,out,9)<0);p16(image+512+2*3,4);
 fv_immutable_cache(&fs);fail=1;assert(fv_read(&fs,&node,10000,out,9)<0&&!fs.fat_cached[0]&&!fs.fat_cached[1]);fail=0;assert(fv_read(&fs,&node,10000,out,9)==9);
 FvNode second=node;second.start=3;second.size-=512;assert(fv_read(&fs,&second,512,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==pattern(1024+j));
 assert(!fv_mount(&fs,NULL,bytes,source));p16(image+512+2*3,2);fv_immutable_cache(&fs);assert(fv_read(&fs,&node,5120,out,9)<0&&!fs.chain_valid);p16(image+512+2*3,4);
 /* Contiguous bulk reads must be gathered, but only on immutable sources. */
 assert(!fv_mount(&fs,NULL,bytes,source));u8 bulk[65536];data_reads=0;biggest=0;
 for(u64 at=0;at<node.size;at+=sizeof bulk){size_t n=MIN((u64)sizeof bulk,node.size-at);assert(fv_read(&fs,&node,at,bulk,n)==(i64)n);for(size_t j=0;j<n;j++)assert(bulk[j]==pattern(at+j));}
 unsigned old_calls=data_reads;assert(old_calls==2000&&biggest==512);
 fv_immutable_cache(&fs);data_reads=0;biggest=0;
 for(u64 at=0;at<node.size;at+=sizeof bulk){size_t n=MIN((u64)sizeof bulk,node.size-at);assert(fv_read(&fs,&node,at,bulk,n)==(i64)n);for(size_t j=0;j<n;j++)assert(bulk[j]==pattern(at+j));}
 assert(data_reads==16&&biggest==65536);printf("PASS gathered immutable FAT extents: %u -> %u payload callbacks, max %zu bytes, no extra cache allocation\n",old_calls,data_reads,biggest);
 /* Swap two physical clusters and rewire all links. File bytes stay exact;
  * assuming contiguity instead of checking the FAT must fail this oracle. */
 u8 swap[512];u8*a=image+22*512+(130-2)*512,*b=image+22*512+(300-2)*512;memcpy(swap,a,512);memcpy(a,b,512);memcpy(b,swap,512);
 p16(image+512+2*129,300);p16(image+512+2*300,131);p16(image+512+2*299,130);p16(image+512+2*130,301);
 assert(!fv_mount(&fs,NULL,bytes,source));fv_immutable_cache(&fs);data_reads=0;biggest=0;
 for(u64 at=7;at<node.size;at+=sizeof bulk){size_t n=MIN((u64)sizeof bulk,node.size-at);assert(fv_read(&fs,&node,at,bulk,n)==(i64)n);for(size_t j=0;j<n;j++)assert(bulk[j]==pattern(at+j));}
 assert(data_reads>16&&data_reads<32&&biggest<=65536);
 assert(fv_read(&fs,&node,node.size,bulk,sizeof bulk)==0);assert(fv_read(&fs,&node,node.size-1,bulk,sizeof bulk)==1&&bulk[0]==pattern(node.size-1));
 /* Failed combined I/O returns failure, never a partial success; a later
  * retry on the immutable source still has to read all requested bytes. */
 fault_at=22*512+70000;assert(fv_read(&fs,&node,65536,bulk,sizeof bulk)<0);fault_at=~0ull;
 assert(fv_read(&fs,&node,65536,bulk,sizeof bulk)==sizeof bulk);for(size_t j=0;j<sizeof bulk;j++)assert(bulk[j]==pattern(65536+j));
 /* A cycle that begins inside a proposed contiguous extent is not hidden. */
 assert(!fv_mount(&fs,NULL,bytes,source));p16(image+512+2*50,20);fv_immutable_cache(&fs);assert(fv_read(&fs,&node,0,bulk,sizeof bulk)<0&&!fs.chain_valid);
 /* exFAT NoFatChain: partial valid-data tail must stay zero, not read
  * uninitialized storage. Also exercise clusters larger than the I/O cap. */
 for(size_t j=22*512;j<bytes;j++)image[j]=pattern(j-22*512);
 memset(&fs,0,sizeof fs);fs.bytes=bytes;fs.read=source;fs.type=FS_EXFAT;fs.cluster=512;fs.clusters=4000;fs.heap=22*512;
 FvNode ex={.start=2,.flags=2,.size=131081,.valid=65537};fv_immutable_cache(&fs);data_reads=0;biggest=0;
 for(u64 at=0;at<ex.size;at+=sizeof bulk){size_t n=MIN((u64)sizeof bulk,ex.size-at);assert(fv_read(&fs,&ex,at,bulk,n)==(i64)n);for(size_t j=0;j<n;j++)assert(bulk[j]==(at+j<ex.valid?pattern(at+j):0));}
 assert(data_reads==2&&biggest==65536);assert(fv_read(&fs,&ex,ex.valid-1,bulk,9)==9&&bulk[0]==pattern(ex.valid-1));for(unsigned j=1;j<9;j++)assert(!bulk[j]);
 fs.cluster=131072;fs.clusters=16;ex.valid=ex.size=200000;data_reads=0;biggest=0;
 for(u64 at=7;at<ex.size;at+=sizeof bulk){size_t n=MIN((u64)sizeof bulk,ex.size-at);assert(fv_read(&fs,&ex,at,bulk,n)==(i64)n);for(size_t j=0;j<n;j++)assert(bulk[j]==pattern(at+j));}
 assert(data_reads==4&&biggest<=65536);
 puts("PASS immutable exFAT NoFatChain: exact partial-valid/zero tail, EOF and 128 KiB clusters with bounded 64 KiB data I/O");
 free(image);printf("PASS immutable FAT metadata cache: read callbacks %u -> %u, bounded 8192-byte cache, exact bytes, remount invalidation, default corruption visibility and failed-fill refusal; not a latency benchmark\n",uncached,cached);
}
