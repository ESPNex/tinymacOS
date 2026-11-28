#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <time.h>
#include <string.h>
#include "tmcbfs2.h"
static int fd;static u64 base,reads;static int rd(void*x,u64 b,void*p){(void)x;reads++;return pread(fd,p,T2_BLOCK,base+b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int wr(void*x,u64 b,const void*p){(void)x;(void)b;(void)p;abort();}static int fl(void*x){(void)x;abort();}static void*al(void*x,size_t n){(void)x;return malloc(n);}static void fr(void*x,void*p){(void)x;free(p);}
#include "/home/user/tinymacOS/storage/tmcbfs2.c"
typedef struct {u64 parent;unsigned skip,cap,n;T2Entry*out;} BatchPrototype;
static int batch_entry(const T2Entry*e,void*p){BatchPrototype*b=p;if(!e->kind||e->parent!=b->parent)return 0;if(b->skip){b->skip--;return 0;}if(b->n<b->cap)b->out[b->n++]=*e;return b->n==b->cap;}
static int batch_prototype(Tmc2*c,u64 parent,unsigned skip,T2Entry*out,unsigned cap){T2Entry dir;if(tmc2_stat(c,parent,&dir)||dir.kind!=T2_DIR)return -1;if(!cap)return 0;BatchPrototype b={parent,skip,cap,0,out};return visit(c,c->super.live,INODES,0,batch_entry,&b)<0?-1:(int)b.n;}
int main(int argc,char**argv){assert(argc==4);fd=open(argv[1],O_RDONLY);assert(fd>=0);base=strtoull(argv[2],0,0)*512;Tmc2 fs;assert(!tmc2_mount(&fs,(T2Io){0,strtoull(argv[3],0,0)/32,rd,wr,fl,al,fr}));T2Entry e;u64 parent=1;const char*parts[]={"Users","Fs2Install","Documents","Pagination"};for(int i=0;i<4;i++){assert(!tmc2_lookup(&fs,parent,parts[i],&e));parent=e.key;}puts("page,skip,entries,baseline_reads,prototype_reads,baseline_cpu_ms,prototype_cpu_ms,exact_entry_match");for(int page=0;page<18;page++){T2Entry baseline[64],fast[64];u64 cookie=0;int r=0,n=0,skip=page*64;reads=0;clock_t start=clock();while(n<64&&(r=tmc2_readdir(&fs,parent,&cookie,&e))==1){if(skip)skip--;else baseline[n++]=e;}assert(r>=0);double ms=1000.0*(clock()-start)/CLOCKS_PER_SEC;u64 oldreads=reads;reads=0;start=clock();int count=batch_prototype(&fs,parent,page*64,fast,64);double newms=1000.0*(clock()-start)/CLOCKS_PER_SEC;assert(count==n&&!memcmp(baseline,fast,n*sizeof(T2Entry)));printf("%d,%d,%d,%llu,%llu,%.3f,%.3f,true\n",page+1,page*64,n,(unsigned long long)oldreads,(unsigned long long)reads,ms,newms);}tmc2_close(&fs);close(fd);}
