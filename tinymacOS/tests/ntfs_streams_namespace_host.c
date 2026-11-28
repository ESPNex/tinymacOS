/* Native namespace bridge, independently formatted NTFS. No host mount. */
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "foreign_volume.h"
static u8*media;static size_t length;static unsigned writes,flushes;static int fail;
static int rd(void*x,u64 at,u32 n,void*p){(void)x;assert(n&&n<=128&&at<=length/512&&n<=length/512-at);if(fail)return -1;memcpy(p,media+4096+at*512,n*512);return 0;}
static int wr(void*x,u64 at,u32 n,const void*p){(void)x;(void)at;(void)n;(void)p;writes++;return -1;}
static int fl(void*x){(void)x;flushes++;return 0;}
static void check(ForeignIo*io,const char*name,const char*file,int selector){
 int ref=open(file,O_RDONLY);assert(ref>=0);struct stat st;assert(!fstat(ref,&st));ForeignEntry e;assert(!nt_volume_stat(io,name,&e)&&!e.dir&&e.size==(u64)st.st_size&&(!selector||e.ro));
 u8 a[4096],b[4096];for(u64 at=0;at<e.size;){size_t n=e.size-at>sizeof a?sizeof a:e.size-at;assert(pread(ref,a,n,at)==(ssize_t)n&&nt_volume_read(io,name,at,b,n)==(i64)n&&!memcmp(a,b,n));at+=n;}
 if(e.size>10){assert(pread(ref,a,7,3)==7&&nt_volume_read(io,name,3,b,7)==7&&!memcmp(a,b,7));assert(pread(ref,a,7,e.size-7)==7&&nt_volume_read(io,name,e.size-7,b,20)==7&&!memcmp(a,b,7));}assert(nt_volume_read(io,name,e.size,b,1)==0);close(ref);
}
int main(int argc,char**argv){
 assert(argc==5);int fd=open(argv[1],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));length=st.st_size;media=malloc(length+8192);assert(media);memset(media,0xa7,length+8192);assert(pread(fd,media+4096,length,0)==(ssize_t)length);close(fd);
 ForeignIo io={.sectors=length/512,.logical_bytes=512,.read=rd,.write=wr,.flush=fl};
 check(&io,"/streams.bin",argv[2],0);check(&io,"/streams.bin::$DATA",argv[2],1);check(&io,"/streams.bin:note",argv[3],1);check(&io,"/streams.bin:note:$DATA",argv[3],1);check(&io,"/streams.bin:café:$DATA",argv[4],1);
 ForeignEntry e,list[32];assert(nt_volume_stat(&io,"/streams.bin:missing",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:note:$INDEX_ALLOCATION",&e)<0);assert(nt_volume_stat(&io,"/streams.bin::bad",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:note/child",&e)<0);assert(nt_volume_stat(&io,"/:note",&e)<0);
 char longname[300]="/streams.bin:";memset(longname+13,'x',256);longname[269]=0;assert(nt_volume_stat(&io,longname,&e)<0);assert(nt_volume_stat(&io,"/streams.bin:\xc0\xaf",&e)<0);char byte;assert(nt_volume_read(&io,"/streams.bin:missing",0,&byte,1)<0);assert(nt_volume_read(&io,"/streams.bin:note:$INDEX_ALLOCATION",0,&byte,1)<0);
 int n=nt_volume_list(&io,"/",list,32,0);assert(n==1&&!strcmp(list[0].name,"streams.bin"));assert(nt_volume_list(&io,"/streams.bin:note",list,32,0)<0);
 assert(nt_volume_write(&io,"/streams.bin:note",0,"NO",2)==FOREIGN_READ_ONLY);assert(nt_volume_create(&io,"/new:note",0)==FOREIGN_READ_ONLY);assert(nt_volume_remove(&io,"/streams.bin:note")==FOREIGN_READ_ONLY);assert(nt_volume_move(&io,"/streams.bin:note","/moved")==FOREIGN_READ_ONLY);assert(nt_volume_move(&io,"/streams.bin","/moved:note")==FOREIGN_READ_ONLY);
 fail=1;assert(nt_volume_stat(&io,"/streams.bin:note",&e)<0);fail=0;check(&io,"/streams.bin:note",argv[3],1);assert(!writes&&!flushes);for(unsigned j=0;j<4096;j++)assert(media[j]==0xa7&&media[4096+length+j]==0xa7);free(media);puts("PASS native NTFS namespace: stat/read named resident and Unicode nonresident streams, offsets/EOF/::$DATA isolation, no synthetic list entries, invalid/missing type and I/O failure recovery; every selector mutation refused BEFORE writes/flushes, outside canaries unchanged");
}
