#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include "tmcbfs2.h"
static int fd;static u64 base,reads;static int rd(void*x,u64 b,void*p){(void)x;reads++;return pread(fd,p,T2_BLOCK,base+b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int wr(void*x,u64 b,const void*p){(void)x;(void)b;(void)p;abort();}static int fl(void*x){(void)x;abort();}static void*al(void*x,size_t n){(void)x;return malloc(n);}static void fr(void*x,void*p){(void)x;free(p);}
int main(int argc,char**argv){assert(argc==4);fd=open(argv[1],O_RDONLY);assert(fd>=0);base=strtoull(argv[2],0,0)*512;Tmc2 fs;assert(!tmc2_mount(&fs,(T2Io){0,strtoull(argv[3],0,0)/32,rd,wr,fl,al,fr}));T2Entry e;u64 parent=1;const char*parts[]={"Users","Fs2Install","Documents","Pagination"};for(int i=0;i<4;i++){assert(!tmc2_lookup(&fs,parent,parts[i],&e));parent=e.key;}puts("page,skip,entries_returned,tree_block_reads,tree_bytes_read,cpu_ms");for(int page=0;page<18;page++){u64 cookie=0;int r=0,n=0,skip=page*64;reads=0;clock_t start=clock();while(n<64&&(r=tmc2_readdir(&fs,parent,&cookie,&e))==1){if(skip)skip--;else n++;}assert(r>=0);double ms=1000.0*(clock()-start)/CLOCKS_PER_SEC;printf("%d,%d,%d,%llu,%llu,%.3f\n",page+1,page*64,n,(unsigned long long)reads,(unsigned long long)(reads*T2_BLOCK),ms);}tmc2_close(&fs);close(fd);}
