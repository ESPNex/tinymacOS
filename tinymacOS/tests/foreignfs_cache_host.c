/* M8.3 regression: bounded opt-in metadata cache on immutable sources.
 * Uncached readers MUST still observe a subsequently corrupt FAT. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "foreignfs.h"
static u8*image;static size_t bytes;static unsigned reads;static int fail;
static void p16(u8*p,unsigned n){p[0]=n;p[1]=n>>8;}static void p32(u8*p,u32 n){for(unsigned j=0;j<4;j++)p[j]=n>>(8*j);}
static int source(void*x,u64 at,void*out,size_t n){(void)x;if(fail||at>bytes||n>bytes-at)return -1;reads++;memcpy(out,image+at,n);return 0;}
static ForeignFs fs;
int main(void){
 bytes=5022*512;image=calloc(1,bytes);assert(image);p16(image+11,512);image[13]=1;p16(image+14,1);image[16]=1;p16(image+17,16);p16(image+19,5022);p16(image+22,20);image[510]=85;image[511]=170;
 p16(image+512,0xfff8);p16(image+514,0xffff);for(unsigned c=2;c<=2001;c++)p16(image+512+2*c,c==2001?0xffff:c+1);
 u8*entry=image+21*512;memcpy(entry,"PROOF   BIN",11);entry[11]=32;p16(entry+26,2);p32(entry+28,2000*512);
 for(size_t j=22*512;j<bytes;j++)image[j]=(u8)((j-22*512)*17+23);
 FvNode root,node;u8 out[9];assert(!fv_mount(&fs,NULL,bytes,source)&&!fv_root(&fs,&root)&&!fv_lookup(&fs,&root,"PROOF.BIN",&node));assert(fs.type==FS_FAT16);
 reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9);unsigned uncached=reads;for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((node.size-9+j)*17+23));
 fv_immutable_cache(&fs);reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9);unsigned cached=reads;assert(cached<uncached/8);
 for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((node.size-9+j)*17+23));
 reads=0;assert(fv_read(&fs,&node,node.size-9,out,9)==9&&reads==1); /* warm retained chain */
 assert(fv_read(&fs,&node,0,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==(u8)(j*17+23));
 assert(fv_read(&fs,&node,512,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((512+j)*17+23));
 /* Remount drops the opt-in cache. Default mode sees changed metadata. */
 assert(!fv_mount(&fs,NULL,bytes,source)&&!fs.immutable_cache&&!fs.fat_cached[0]&&!fs.fat_cached[1]);p16(image+512+2*3,3);assert(fv_read(&fs,&node,10000,out,9)<0);p16(image+512+2*3,4);
 fv_immutable_cache(&fs);fail=1;assert(fv_read(&fs,&node,10000,out,9)<0&&!fs.fat_cached[0]&&!fs.fat_cached[1]);fail=0;assert(fv_read(&fs,&node,10000,out,9)==9);
 FvNode second=node;second.start=3;second.size-=512;assert(fv_read(&fs,&second,512,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((1024+j)*17+23));
 assert(!fv_mount(&fs,NULL,bytes,source));p16(image+512+2*3,2);fv_immutable_cache(&fs);assert(fv_read(&fs,&node,5120,out,9)<0&&!fs.chain_valid);p16(image+512+2*3,4);
 free(image);printf("PASS immutable FAT metadata cache: read callbacks %u -> %u, bounded 8192-byte cache, exact bytes, remount invalidation, default corruption visibility and failed-fill refusal; not a latency benchmark\n",uncached,cached);
}
