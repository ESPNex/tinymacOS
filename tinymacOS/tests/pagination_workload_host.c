/* Independent read-only A/B workload identity check, stopped disposable disks. */
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include "tmcbfs2.h"
#include "sha256.h"
static int fd;static u64 base;static int rd(void*x,u64 b,void*p){(void)x;return pread(fd,p,T2_BLOCK,base+b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int wr(void*x,u64 b,const void*p){(void)x;(void)b;(void)p;abort();}static int fl(void*x){(void)x;abort();}
static void*al(void*x,size_t n){(void)x;return malloc(n);}static void fr(void*x,void*p){(void)x;free(p);}
int main(int argc,char**argv){
 assert(argc==4);fd=open(argv[1],O_RDONLY);assert(fd>=0);base=strtoull(argv[2],0,0)*512;Tmc2 fs;assert(!tmc2_mount(&fs,(T2Io){0,strtoull(argv[3],0,0)/32,rd,wr,fl,al,fr}));
 T2Entry e;u64 parent=1;const char*parts[]={"Users","Fs2Install","Documents","Pagination"};for(unsigned j=0;j<4;j++){assert(!tmc2_lookup(&fs,parent,parts[j],&e)&&e.kind==T2_DIR);parent=e.key;}
 SHA256 hash;sha_init(&hash);unsigned count=0;u64 cookie=0;int r;u8 data[4096];
 while((r=tmc2_readdir(&fs,parent,&cookie,&e))==1){sha_update(&hash,e.name,strlen(e.name)+1);sha_update(&hash,&e.kind,sizeof e.kind);sha_update(&hash,&e.size,sizeof e.size);for(u64 at=0;at<e.size;){size_t n=e.size-at>sizeof data?sizeof data:e.size-at;assert(tmc2_read(&fs,e.key,at,data,n)==(i64)n);sha_update(&hash,data,n);at+=n;}count++;}
 assert(!r&&count==1101);u8 result[32];sha_final(&hash,result);printf("{\"files\":%u,\"sha256_names_kind_sizes_all_content\":\"",count);for(unsigned j=0;j<32;j++)printf("%02x",result[j]);puts("\",\"read_only\":true}");tmc2_close(&fs);close(fd);
}
