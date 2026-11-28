/* Actual HFS+/HFSX/APFS readers on authored on-disk structural fixtures.
 * This is not a claim of fsck-valid formatted volumes or macOS interoperability. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "foreign_volume.h"
static int input,source_failure;static u64 bytes;static long allocations,budget=-1;
void*image_mem_alloc(size_t n){if(!budget)return NULL;if(budget>0)budget--;void*p=calloc(1,n);if(p)allocations++;return p;}
void image_mem_free(void*p){if(p){assert(allocations>0);allocations--;free(p);}}
void retail_stop(void){abort();}
static void*allocate(void*x,size_t n){(void)x;return image_mem_alloc(n);}static void release(void*x,void*p){(void)x;image_mem_free(p);}
static int read_blocks(void*x,u64 at,u32 n,void*out){(void)x;if(source_failure||at>bytes/512||n>bytes/512-at)return -1;return pread(input,out,n*512,at*512)==(long)n*512?0:-1;}
static int write_blocks(void*x,u64 at,u32 n,const void*in){(void)x;(void)at;(void)n;(void)in;abort();}
int main(int argc,char**argv){
 assert(argc==3);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat file;assert(!fstat(input,&file));bytes=file.st_size;
 int apfs=!strncmp(argv[2],"apfs",4),bad=strstr(argv[2],"bad")!=NULL,sensitive=!strcmp(argv[2],"hfsx");
 ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=read_blocks,.write=write_blocks,.alloc=allocate,.free=release};
 int(*statv)(ForeignIo*,const char*,ForeignEntry*)=apfs?apfs_volume_stat:hfs_volume_stat;
 int(*listv)(ForeignIo*,const char*,ForeignEntry*,int,int)=apfs?apfs_volume_list:hfs_volume_list;
 i64(*readv)(ForeignIo*,const char*,u64,void*,size_t)=apfs?apfs_volume_read:hfs_volume_read;
 char long_prefix[256]="/";for(int j=0;j<80;j++)memcpy(long_prefix+1+j*3,"界",3);long_prefix[241]=0;
 const char*prefix=apfs?(!strcmp(argv[2],"apfs-long")?long_prefix:"/Test APFS"):"";char path[1024];ForeignEntry e,out[2];u8 buffer[8192];
 snprintf(path,sizeof path,"%s/café.txt",prefix);
 if(bad){assert(statv(&io,path,&e)<0);assert(!allocations);close(input);puts("PASS actual Apple volume reader: malformed/dirty/encrypted fixture refusal and no owned allocation leaks");return 0;}
 if(apfs){assert(!apfs_volume_validate(&io));assert(listv(&io,"/",out,2,0)==1&&!strcmp(out[0].name,prefix+1));assert(!statv(&io,(!strcmp(argv[2],"apfs-cp")?"/Volume 2/café.txt":"/Volume 1/café.txt"),&e)&&e.size==70123);}
 assert(!statv(&io,path,&e)&&e.ro&&!e.dir&&e.size==70123);assert(!allocations);
 if(!strcmp(argv[2],"hfs-links")){assert(!statv(&io,"/TimeMachine",&e)&&e.dir);assert(readv(&io,"/TimeMachine/inside.txt",65533,buffer,9)==9);for(unsigned j=0;j<9;j++)assert(buffer[j]==(u8)((65533+j)*17+23));}
 const char*names[]={"café.txt","Documenti/inside.txt","link","compressed"};
 for(unsigned k=0;k<COUNT(names);k++){
  snprintf(path,sizeof path,"%s/%s",prefix,names[k]);assert(!statv(&io,path,&e)&&!e.dir&&e.ro&&e.size==70123);
  for(u64 at=0;at<70123;){size_t n=MIN((u64)sizeof buffer,70123-at);assert(readv(&io,path,at,buffer,n)==(i64)n);for(size_t j=0;j<n;j++)assert(buffer[j]==(u8)((at+j)*17+23));at+=n;assert(!allocations);}
  assert(!readv(&io,path,70123,buffer,1));assert(readv(&io,path,65533,buffer,9)==9);for(unsigned j=0;j<9;j++)assert(buffer[j]==(u8)((65533+j)*17+23));
 }
 snprintf(path,sizeof path,"%s/empty",prefix);assert(!statv(&io,path,&e)&&e.size==0&&!e.dir&&!readv(&io,path,0,buffer,1));
 snprintf(path,sizeof path,"%s/CAFÉ.TXT",prefix);assert(sensitive?statv(&io,path,&e)<0:!statv(&io,path,&e));
 snprintf(path,sizeof path,"%s/cafe\xcc\x81.txt",prefix);assert(!statv(&io,path,&e)&&e.size==70123);
 snprintf(path,sizeof path,"%s/",prefix);assert(!statv(&io,path,&e)&&e.dir);int count=0;
 for(;;){int n=listv(&io,path,out,2,count);assert(n>=0&&n<=2);for(int j=0;j<n;j++)assert(out[j].ro&&out[j].name[0]);count+=n;if(n<2)break;}assert(count==(!strcmp(argv[2],"hfs-links")?7:6));
 snprintf(path,sizeof path,"%s/hello.txt",prefix);assert(readv(&io,path,0,buffer,sizeof buffer)==19&&!memcmp(buffer,"APPLE_VOLUME_PROOF\n",19));
 snprintf(path,sizeof path,"%s/missing",prefix);assert(statv(&io,path,&e)<0);
 snprintf(path,sizeof path,"%s/Documenti/../café.txt",prefix);assert(statv(&io,path,&e)<0);
 source_failure=1;assert(statv(&io,path,&e)<0);source_failure=0;assert(!allocations);
 snprintf(path,sizeof path,"%s/compressed",prefix);int reached=0;
 for(long allowed=0;allowed<256;allowed++){budget=allowed;int r=statv(&io,path,&e);assert(!allocations);if(!r){reached=1;break;}}budget=-1;assert(reached);
 close(input);puts("PASS actual Apple volume readers: root/list pagination, nested Unicode/case/normalization paths, symlink, inline decmpfs, multi-cluster reads/EOF, read-only behavior and OOM/I/O cleanup");
}
