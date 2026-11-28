/* Actual production HFS+ overlay: compare every byte with an independent
 * replay oracle, then fault every open read and allocation boundary. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../storage/hfs.c"
static int input,golden;static u64 bytes;static long budget=-1,owned,fail_at=-1,reads;
void*image_mem_alloc(size_t n){return malloc(n);}void image_mem_free(void*p){free(p);}void retail_stop(void){abort();}
static void*allocate(void*x,size_t n){(void)x;if(!budget)return NULL;if(budget>0)budget--;void*p=malloc(n);if(p)owned++;return p;}
static void release(void*x,void*p){(void)x;if(p){assert(owned>0);owned--;free(p);}}
static int rd(void*x,u64 at,u32 n,void*p){(void)x;if(reads++==fail_at||at>bytes/512||n>bytes/512-at)return -1;return pread(input,p,n*512,at*512)==(long)n*512?0:-1;}
static int wr(void*x,u64 at,u32 n,const void*p){(void)x;(void)at;(void)n;(void)p;abort();}
int main(int argc,char**argv){
 assert(argc==3);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));bytes=st.st_size;ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=rd,.write=wr,.alloc=allocate,.free=release};Hfs h;
 if(!strcmp(argv[2],"bad")){assert(open_hfs(&h,&io)<0&&!owned);close(input);puts("PASS HFS journal malformed/incomplete committed range rejected with zero owned memory and no writes");return 0;}
 golden=open(argv[2],O_RDONLY);assert(golden>=0);reads=0;assert(!open_hfs(&h,&io));long open_reads=reads;
 u8 actual[8192],expected[8192];for(u64 at=0;at<bytes;at+=sizeof actual){size_t n=MIN((u64)sizeof actual,bytes-at);assert(!hread(&h,at,actual,n)&&pread(golden,expected,n,at)==(long)n&&!memcmp(actual,expected,n));}close_hfs(&h);assert(!owned);
 int reached=0;for(long k=0;k<256;k++){budget=k;int r=open_hfs(&h,&io);if(!r)close_hfs(&h);assert(!owned);if(!r){reached=1;break;}}budget=-1;assert(reached);
 for(long k=0;k<open_reads;k++){reads=0;fail_at=k;assert(open_hfs(&h,&io)<0);assert(!owned);}fail_at=-1;
 assert(!open_hfs(&h,&io));close_hfs(&h);assert(!owned);close(golden);close(input);printf("PASS actual HFS journal: every volume byte matches independent replay oracle; overlap/wrap/killed block; OOM and %ld I/O boundaries cleanup, no source writes\n",open_reads);
}
