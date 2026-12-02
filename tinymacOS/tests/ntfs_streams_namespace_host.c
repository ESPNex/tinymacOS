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
static u8*media;static size_t length;static unsigned writes,flushes;static int fail,fail_write;
static int rd(void*x,u64 at,u32 n,void*p){(void)x;assert(n&&n<=128&&at<=length/512&&n<=length/512-at);if(fail)return -1;memcpy(p,media+4096+at*512,n*512);return 0;}
static int wr(void*x,u64 at,u32 n,const void*p){(void)x;assert(n&&n<=128&&at<=length/512&&n<=length/512-at);if(fail_write)return -1;writes++;memcpy(media+4096+at*512,p,n*512);return 0;}
static int fl(void*x){(void)x;flushes++;return 0;}
static void check(ForeignIo*io,const char*name,const char*file,int selector){
 int ref=open(file,O_RDONLY);assert(ref>=0);struct stat st;assert(!fstat(ref,&st));ForeignEntry e;assert(!nt_volume_stat(io,name,&e)&&!e.dir&&e.size==(u64)st.st_size&&(!selector||!e.ro));
 u8 a[4096],b[4096];for(u64 at=0;at<e.size;){size_t n=e.size-at>sizeof a?sizeof a:e.size-at;assert(pread(ref,a,n,at)==(ssize_t)n&&nt_volume_read(io,name,at,b,n)==(i64)n&&!memcmp(a,b,n));at+=n;}
 if(e.size>10){assert(pread(ref,a,7,3)==7&&nt_volume_read(io,name,3,b,7)==7&&!memcmp(a,b,7));assert(pread(ref,a,7,e.size-7)==7&&nt_volume_read(io,name,e.size-7,b,20)==7&&!memcmp(a,b,7));}assert(nt_volume_read(io,name,e.size,b,1)==0);close(ref);
}
int main(int argc,char**argv){
 assert(argc==6);int fd=open(argv[1],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));length=st.st_size;media=malloc(length+8192);assert(media);memset(media,0xa7,length+8192);assert(pread(fd,media+4096,length,0)==(ssize_t)length);close(fd);
 ForeignIo io={.sectors=length/512,.logical_bytes=512,.read=rd,.write=wr,.flush=fl};
 check(&io,"/streams.bin",argv[2],0);check(&io,"/streams.bin::$DATA",argv[2],1);check(&io,"/streams.bin:note",argv[3],1);check(&io,"/streams.bin:note:$DATA",argv[3],1);check(&io,"/streams.bin:café:$DATA",argv[4],1);
 ForeignEntry e,list[32];assert(nt_volume_stat(&io,"/streams.bin:missing",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:note:$INDEX_ALLOCATION",&e)<0);assert(nt_volume_stat(&io,"/streams.bin::bad",&e)<0);assert(nt_volume_stat(&io,"/streams.bin:note/child",&e)<0);assert(nt_volume_stat(&io,"/:note",&e)<0);
 char longname[300]="/streams.bin:";memset(longname+13,'x',256);longname[269]=0;assert(nt_volume_stat(&io,longname,&e)<0);assert(nt_volume_stat(&io,"/streams.bin:\xc0\xaf",&e)<0);char byte;assert(nt_volume_read(&io,"/streams.bin:missing",0,&byte,1)<0);assert(nt_volume_read(&io,"/streams.bin:note:$INDEX_ALLOCATION",0,&byte,1)<0);
 int n=nt_volume_list(&io,"/",list,32,0);assert(n==1&&!strcmp(list[0].name,"streams.bin"));assert(nt_volume_list(&io,"/streams.bin:note",list,32,0)<0);
 assert(nt_volume_create(&io,"/new:note",0)==FOREIGN_MISSING);assert(nt_volume_create(&io,"/streams.bin:note",1)==FOREIGN_READ_ONLY);assert(nt_volume_remove(&io,"/streams.bin:note")==FOREIGN_READ_ONLY);assert(nt_volume_move(&io,"/streams.bin:note","/moved")==FOREIGN_READ_ONLY);assert(nt_volume_move(&io,"/streams.bin","/moved:note")==FOREIGN_READ_ONLY);
 ForeignIo read_only=io;read_only.write=0;assert(nt_volume_write(&read_only,"/streams.bin:note",0,"NO",2)==FOREIGN_READ_ONLY);assert(!nt_volume_stat(&read_only,"/streams.bin:note",&e)&&e.ro);
 fail=1;assert(nt_volume_stat(&io,"/streams.bin:note",&e)<0);fail=0;check(&io,"/streams.bin:note",argv[3],1);assert(!writes);
 assert(nt_volume_write(&io,"/streams.bin::$DATA",0,"NO",2)<0&&!writes); /* unnamed stream alias stays denied */
 struct stat ads_stat;assert(!stat(argv[3],&ads_stat));assert(nt_volume_stat(&io,"/streams.bin:note",&e)==0&&!e.ro&&e.size==(u64)ads_stat.st_size); /* writable on a clean RW volume */
 u8*payload=malloc(131101),*back=malloc(131101);assert(payload&&back);for(unsigned j=0;j<131101;j++)payload[j]=(j*53+19)&255;
 assert(nt_volume_write(&io,"/streams.bin:note:$DATA",0,payload,131101)==131101);
 assert(nt_volume_stat(&io,"/streams.bin:note",&e)==0&&e.size==131101&&!e.ro);
 assert(nt_volume_read(&io,"/streams.bin:note",0,back,131101)==131101&&!memcmp(payload,back,131101));
 assert(nt_volume_write(&io,"/streams.bin:note",0,"short",5)==5);
 assert(nt_volume_stat(&io,"/streams.bin:note",&e)==0&&e.size==5);
 memset(back,0,131101);assert(nt_volume_read(&io,"/streams.bin:note",0,back,16)==5&&!memcmp(back,"short",5));
 assert(!nt_volume_create(&io,"/streams.bin:new",0));assert(nt_volume_stat(&io,"/streams.bin:new",&e)==0&&e.size==0&&!e.ro);assert(nt_volume_create(&io,"/streams.bin:new",0)==FOREIGN_EXISTS);
 assert(nt_volume_write(&io,"/streams.bin:new",0,payload,65537)==65537);assert(nt_volume_stat(&io,"/streams.bin:new:$DATA",&e)==0&&e.size==65537);
 assert(nt_volume_read(&io,"/streams.bin:new",0,back,65537)==65537&&!memcmp(payload,back,65537));
 assert(nt_volume_write(&io,"/streams.bin:café",0,payload,131101)==131101);assert(nt_volume_read(&io,"/streams.bin:café:$DATA",0,back,131101)==131101&&!memcmp(payload,back,131101));
 struct stat base_stat;assert(!stat(argv[2],&base_stat));assert(nt_volume_stat(&io,"/streams.bin",&e)==0&&e.size==(u64)base_stat.st_size);check(&io,"/streams.bin",argv[2],0);
 unsigned before=writes;fail_write=1;assert(nt_volume_write(&io,"/streams.bin:new",0,"X",1)<0);fail_write=0;assert(writes==before);
 for(unsigned j=0;j<4096;j++)assert(media[j]==0xa7&&media[4096+length+j]==0xa7);
 int out=open(argv[5],O_CREAT|O_TRUNC|O_WRONLY,0600);assert(out>=0&&write(out,media+4096,length)==(ssize_t)length&&!fsync(out)&&!close(out));free(payload);free(back);free(media);puts("PASS native NTFS namespace: named resident/nonresident ADS reads and writes; named ADS create/overwrite/growth/truncate (resident promotion), Unicode ADS, canonical :$DATA; unnamed selector and other selector mutations refused, base data unchanged, failed I/O/canaries checked");
}
