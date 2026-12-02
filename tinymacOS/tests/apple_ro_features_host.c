/* Deterministic component fixtures, not a final M8 or real-volume acceptance. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apple_unicode.h"
#include "apple_compression.h"
#include "foreign_path.h"
static void*allocate(void*x,size_t n){(void)x;return calloc(1,n);}
static void release(void*x,void*p){(void)x;free(p);}
static size_t allocation_cap=~(size_t)0,largest_allocation;
void*image_mem_alloc(size_t n){if(n>largest_allocation)largest_allocation=n;return n>allocation_cap?NULL:calloc(1,n);}
void image_mem_free(void*p){free(p);}
void retail_stop(void){abort();}
void panic(const char*message,u64 a,u64 b){fprintf(stderr,"panic %s %llu %llu\n",message,(unsigned long long)a,(unsigned long long)b);abort();}
typedef struct {u8*attribute,*resource;size_t na,nr;} Data;
static i64 carrier(u8*data,size_t bytes,u64 off,void*out,size_t n,u64*size){if(size)*size=bytes;if(!out)return 0;if(off>=bytes)return 0;n=MIN((u64)n,bytes-off);memcpy(out,data+off,n);return n;}
static i64 attr(void*x,u64 off,void*out,size_t n,u64*size){Data*d=x;return carrier(d->attribute,d->na,off,out,n,size);}
static i64 rsrc(void*x,u64 off,void*out,size_t n,u64*size){Data*d=x;return carrier(d->resource,d->nr,off,out,n,size);}
static u8*load(const char*path,size_t*n){FILE*f=fopen(path,"rb");assert(f);assert(!fseek(f,0,SEEK_END));long bytes=ftell(f);assert(bytes>=0);rewind(f);u8*p=malloc(bytes+1);assert(p&&fread(p,1,bytes,f)==(size_t)bytes);fclose(f);*n=bytes;return p;}
static void content(Data*d){AppleCompressed c={d,attr,rsrc};u32 type;u64 size;assert(!apple_compressed_info(&c,&type,&size)&&size==70123);
 u8 out[8192];for(u64 at=0;at<size;){size_t n=MIN((u64)sizeof out,size-at);assert(apple_compressed_read(&c,at,out,n)==(i64)n);for(size_t j=0;j<n;j++)assert(out[j]==(u8)((at+j)*17+23));at+=n;}
 assert(apple_compressed_read(&c,size,out,1)==0);assert(apple_compressed_read(&c,65533,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((65533+j)*17+23));
}
static int encoded_read(void*x,u64 at,void*out,size_t n){Data*d=x;if(at>d->na||n>d->na-at)return -1;memcpy(out,d->attribute+at,n);return 0;}
static void streaming_lzvn(void){
 /* One literal + distance-one match, then 65537 large overlapping matches.
  * Independent authored token stream crosses both input and history windows. */
 const unsigned matches=65537;size_t encoded=4+2*matches+8;u64 decoded=4ull+271ull*matches;
 Data d={.attribute=malloc(encoded+1),.na=encoded};assert(d.attribute);u8*b=d.attribute;
 b[0]=0xe1;b[1]='a';b[2]=0;b[3]=1;for(unsigned j=0;j<matches;j++){b[4+j*2]=0xf0;b[5+j*2]=255;}
 memset(b+encoded-8,0,8);b[encoded-8]=6;u8 out[8192];
 allocation_cap=131072;largest_allocation=0;
 u64 offsets[]={0,65530,131070,decoded-sizeof out};
 for(unsigned j=0;j<COUNT(offsets);j++){
  assert(!image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded,decoded,offsets[j],out,sizeof out));
  for(unsigned k=0;k<sizeof out;k++)assert(out[k]=='a');
 }
 assert(largest_allocation<=allocation_cap);
 assert(image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded-1,decoded,0,out,1)<0);
 b[encoded]=0;d.na++;assert(image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded+1,decoded,0,out,1)<0);d.na--;
 assert(image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded,decoded-1,0,out,1)<0);
 b[3]=0;assert(image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded,decoded,0,out,1)<0);b[3]=1;
 allocation_cap=65536;assert(image8_data_decode(IMAGE8_DATA_LZVN,&d,encoded_read,0,encoded,decoded,0,out,1)<0);
 allocation_cap=~(size_t)0;free(b);
 puts("PASS LZVN streaming: >16 MiB output with <=128 KiB individual allocation, overlapping matches, refill/history boundaries, truncation/trailing/length/distance/OOM refusal");
}
int main(int argc,char**argv){assert(argc==2);streaming_lzvn();ForeignIo io={.alloc=allocate,.free=release};
 assert(apple_name_equal(&io,"ab","a\xe2\x80\x8c" "b",APPLE_NAME_HFS_FOLD)==1);
 assert(apple_name_equal(&io,"ab","a\xe2\x80\x8c" "b",APPLE_NAME_HFS_NORMAL)==0);
 assert(apple_name_equal(&io,"","\xe2\x80\x8c",APPLE_NAME_HFS_FOLD)==1);
 assert(apple_name_equal(&io,"A","a",APPLE_NAME_HFS_FOLD)==1);
 assert(apple_name_equal(&io,"a\xcd\x85\xcc\x81","a\xcc\x81\xcd\x85",APPLE_NAME_HFS_FOLD)==1);
 assert(apple_name_equal(&io,"café","CAFE\xcc\x81",APPLE_NAME_HFS_FOLD)==1);
 assert(apple_name_equal(&io,"Straße","STRASSE",APPLE_NAME_HFS_FOLD)==0);
 assert(apple_name_equal(&io,"\xf0\x90\x90\x80","\xf0\x90\x90\xa8",APPLE_NAME_HFS_FOLD)==0);
 assert(apple_name_equal(&io,"Straße","STRASSE",APPLE_NAME_APFS_FOLD)==1);
 assert(apple_name_equal(&io,"café","cafe\xcc\x81",APPLE_NAME_APFS_NORMAL)==1);
 assert(apple_name_equal(&io,"café","cafe\xcc\x81",APPLE_NAME_EXACT)==0);
 assert(apple_name_equal(&io,"각","\xe1\x84\x80\xe1\x85\xa1\xe1\x86\xa8",APPLE_NAME_APFS_NORMAL)==1);
 assert(apple_name_equal(&io,"a\xcc\x81\xcc\xa3","a\xcc\xa3\xcc\x81",APPLE_NAME_APFS_NORMAL)==1);
 assert(apple_name_equal(&io,"\xe1\xb2\x90","\xe1\x83\x90",APPLE_NAME_APFS_FOLD)==0); /* Unicode 11 case pair, not Unicode 9 */
 assert(apple_name_equal(&io,"\xc0\xaf","/",APPLE_NAME_APFS_NORMAL)<0);
 u32 h1,h2,h3;assert(!apple_name_hash22(&io,"café",APPLE_NAME_APFS_NORMAL,&h1));assert(!apple_name_hash22(&io,"cafe\xcc\x81",APPLE_NAME_APFS_NORMAL,&h2)&&h1==h2);
 assert(!apple_name_hash22(&io,"Straße",APPLE_NAME_APFS_FOLD,&h1));assert(!apple_name_hash22(&io,"STRASSE",APPLE_NAME_APFS_FOLD,&h2)&&h1==h2);
 assert(!apple_name_hash22(&io,"A",APPLE_NAME_APFS_NORMAL,&h1));assert(!apple_name_hash22(&io,"a",APPLE_NAME_APFS_NORMAL,&h3)&&h1!=h3);
 assert(apple_name_hash22(&io,"\xc0\xaf",APPLE_NAME_APFS_NORMAL,&h1)<0);
 char*p=foreign_link_path(&io,"/parent/",8,"../real",7,"/file");assert(p&&!strcmp(p,"/real/file"));free(p);
 p=foreign_link_path(&io,"/parent/",8,"/../../root",11,"");assert(p&&!strcmp(p,"/root"));free(p);
 unsigned kinds[]={1,3,4,7,8,9,10,11,12,13,14};
 for(unsigned j=0;j<COUNT(kinds);j++){char path[512];Data d={0};snprintf(path,sizeof path,"%s/%u.attr",argv[1],kinds[j]);d.attribute=load(path,&d.na);
  snprintf(path,sizeof path,"%s/%u.rsrc",argv[1],kinds[j]);d.resource=load(path,&d.nr);content(&d);
  if(kinds[j]==3){d.attribute[d.na-1]^=1;AppleCompressed c={&d,attr,rsrc};u8 out[4];assert(apple_compressed_read(&c,0,out,sizeof out)<0);}
  free(d.attribute);free(d.resource);
 }
 puts("PASS component fixtures: versioned Unicode normalization/folding, confined symlink paths, eleven decmpfs carrier types, cross-block reads, EOF and bad Adler32 refusal; not final M8 acceptance");
}
