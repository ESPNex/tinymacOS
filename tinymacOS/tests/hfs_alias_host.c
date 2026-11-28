/* Actual HFS+ public namespace on authored AliasRecord v2 resources. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "foreign_volume.h"
static int fd;static u64 bytes;static long owned,budget=-1,reads,fail_at=-1;
void*image_mem_alloc(size_t n){return malloc(n);}void image_mem_free(void*p){free(p);}void retail_stop(void){abort();}
static void*al(void*x,size_t n){(void)x;if(!budget)return NULL;if(budget>0)budget--;void*p=malloc(n);if(p)owned++;return p;}static void fr(void*x,void*p){(void)x;if(p){assert(owned>0);owned--;free(p);}}
static int rd(void*x,u64 at,u32 n,void*p){(void)x;if(reads++==fail_at||at>bytes/512||n>bytes/512-at)return -1;return pread(fd,p,n*512,at*512)==(long)n*512?0:-1;}
static int wr(void*x,u64 at,u32 n,const void*p){(void)x;(void)at;(void)n;(void)p;abort();}
int main(int argc,char**argv){
 assert(argc==3);fd=open(argv[1],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));bytes=st.st_size;ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=rd,.write=wr,.alloc=al,.free=fr};ForeignEntry e;u8 data[8192];
 assert(!hfs_volume_stat(&io,"/café.txt",&e)&&e.size==70123&&!owned);
 if(!strcmp(argv[2],"bad")){assert(hfs_volume_stat(&io,"/alias-file",&e)<0&&!owned);assert(hfs_volume_read(&io,"/alias-file",0,data,1)<0&&!owned);close(fd);puts("PASS actual HFS alias: invalid resource/identity/stale/external alias refused; zero owned allocations, no writes");return 0;}
 const char*paths[]={"/alias-file","/alias-folder/inside.txt","/alias-chain","/alias-unicode","/alias-symlink"};
 for(unsigned j=0;j<COUNT(paths);j++){
  assert(!hfs_volume_stat(&io,paths[j],&e)&&!e.dir&&e.ro&&e.size==70123&&!owned);
  for(u64 at=0;at<70123;){size_t n=MIN((u64)sizeof data,70123-at);assert(hfs_volume_read(&io,paths[j],at,data,n)==(i64)n&&!owned);for(size_t k=0;k<n;k++)assert(data[k]==(u8)((at+k)*17+23));at+=n;}
  assert(!hfs_volume_read(&io,paths[j],70123,data,1));assert(hfs_volume_read(&io,paths[j],65533,data,9)==9);for(unsigned k=0;k<9;k++)assert(data[k]==(u8)((65533+k)*17+23));
 }
 assert(!hfs_volume_stat(&io,"/alias-folder",&e)&&e.dir);ForeignEntry children[2];assert(hfs_volume_list(&io,"/alias-folder",children,2,0)==1&&!strcmp(children[0].name,"inside.txt"));
 const char*bad[]={"/alias-cycle-a","/alias-cycle-b","/alias-dangling"};for(unsigned j=0;j<COUNT(bad);j++){assert(hfs_volume_stat(&io,bad[j],&e)<0&&!owned);assert(hfs_volume_read(&io,bad[j],0,data,1)<0&&!owned);}
 int reached=0;for(long k=0;k<256;k++){budget=k;int r=hfs_volume_stat(&io,"/alias-chain",&e);assert(!owned);if(!r){reached=1;break;}}budget=-1;assert(reached);
 reads=0;assert(!hfs_volume_stat(&io,"/alias-chain",&e));long total=reads;
 for(long k=0;k<total;k++){fail_at=k;reads=0;assert(hfs_volume_stat(&io,"/alias-chain",&e)<0&&!owned);}fail_at=-1;close(fd);
 printf("PASS actual HFS AliasRecord v2: resource map, file/folder/chain/Unicode volume and symlink, byte-exact EOF/cross64KiB; stale/cycle refusal; OOM and %ld I/O boundaries cleanup; read-only\n",total);
}
