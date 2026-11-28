/* Component checks for real image parser/codec/CRC code, not final M8. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "image8.h"
static u8*data;static size_t bytes;static unsigned pages;static int fail=-1;
void*image_mem_alloc(size_t n){return calloc(1,n);}
void image_mem_free(void*p){free(p);}
void retail_stop(void){abort();}
static void*allocate(void*x,size_t n){(void)x;assert(n==4096);if(fail==0)return NULL;if(fail>0)fail--;void*p=calloc(1,n);if(p)pages++;return p;}
static void release(void*x,void*p){(void)x;assert(p&&pages);pages--;free(p);}
static int source(void*x,u64 at,void*out,size_t n){(void)x;if(at>bytes||n>bytes-at)return -1;memcpy(out,data+at,n);return 0;}
static int virtual_source(void*x,u64 at,void*out,size_t n){(void)x;(void)at;memset(out,0,n);return 0;}
static Image8 image;static u8 scratch[65536];
static void primitive_checks(void){
 const char*s="123456789";assert(image8_crc32(0,s,9)==0xcbf43926u);
 for(unsigned j=0;j<=9;j++)assert(image8_crc_combine(image8_crc32(0,s,j),image8_crc32(0,s+j,9-j),9-j)==0xcbf43926u);
 u8*z=calloc(1,65536);assert(z);for(unsigned j=0;j<=65536;j=j?j*2:1)assert(image8_crc_zeros(j)==image8_crc32(0,z,j));free(z);
 assert(!image8_decode_alloc(&image,NULL,IMAGE8_ADDRESS_LIMIT,virtual_source,scratch,sizeof scratch,NULL,allocate,release));
 assert(image.bytes==IMAGE8_ADDRESS_LIMIT&&!image8_read(&image,image.bytes-16,scratch,16));assert(image8_read(&image,image.bytes-1,scratch,2)<0);image8_release(&image);
}
int main(int argc,char**argv){assert(argc==6);primitive_checks();
 FILE*f=fopen(argv[1],"rb");assert(f);assert(!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>=512);rewind(f);bytes=n;data=malloc(bytes);assert(data&&fread(data,1,bytes,f)==bytes);fclose(f);
 if(!strcmp(argv[2],"oom")){
  int success=0;for(int budget=0;budget<64;budget++){
   fail=budget;int result=image8_decode_alloc(&image,NULL,bytes,source,scratch,sizeof scratch,image8_codec_read,allocate,release);
   image8_release(&image);assert(!pages);if(!result){success=1;break;}
  }assert(success);free(data);puts("PASS every parser allocation-failure boundary and partial-page cleanup");return 0;
 }
 int decoded=image8_decode_alloc(&image,NULL,bytes,source,scratch,sizeof scratch,image8_codec_read,allocate,release);
 if(!strcmp(argv[2],"parse-fail")||!strcmp(argv[2],"oom")){assert(decoded<0);goto done;}
 assert(!decoded);assert(image.bytes==strtoull(argv[3],NULL,10));
 int verified=image8_verify(&image,scratch,sizeof scratch,image8_codec_crc);
 if(!strcmp(argv[2],"verify-fail")){assert(verified==-1);goto done;}
 if(!strcmp(argv[2],"unknown")){assert(verified==-2);goto done;}
 assert(!verified);assert(image.checksum_count==strtoull(argv[5],NULL,10));
 if(!strcmp(argv[4],"zero")){
  assert(!image8_read(&image,image.bytes-17,scratch,17));for(unsigned j=0;j<17;j++)assert(!scratch[j]);
 }else{
  u64 at=image.bytes-17;assert(!image8_read(&image,at,scratch,17));for(unsigned j=0;j<17;j++)assert(scratch[j]==(u8)((at+j)*17+23));
 }
 assert(image8_read(&image,image.bytes-1,scratch,2)<0);
done:image8_release(&image);assert(!pages);free(data);
 puts("PASS image component fixture: real mapper/codecs/checksums, bounds and owned-page release; not final M8 acceptance");
}
