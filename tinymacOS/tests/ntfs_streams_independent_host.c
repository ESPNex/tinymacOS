/* Private RO reader against mkntfs/ntfscp data, never the product formatter. */
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include "foreignfs.h"
static int fd;static u64 length;static unsigned owned;
static int rd(void*x,u64 at,void*p,size_t n){(void)x;return at>length||n>length-at?-1:pread(fd,p,n,at)==(ssize_t)n?0:-1;}
static void*al(void*x,size_t n){(void)x;void*p=malloc(n);if(p)owned++;return p;}
static void fr(void*x,void*p){(void)x;assert(p&&owned);owned--;free(p);}
int main(int argc,char**argv){
 assert(argc==4);fd=open(argv[1],O_RDONLY);assert(fd>=0);struct stat st;assert(!fstat(fd,&st));length=st.st_size;ForeignFs*f=calloc(1,sizeof *f);assert(f);assert(!fv_mount_alloc(f,NULL,length,rd,al,fr));FvNode root,node;assert(!fv_root(f,&root)&&!fv_lookup(f,&root,argv[2],&node));
 int ref=open(argv[3],O_RDONLY);assert(ref>=0&&!fstat(ref,&st)&&node.size==(u64)st.st_size);u8 a[4096],b[4096];for(u64 at=0;at<node.size;){size_t n=node.size-at>sizeof a?sizeof a:node.size-at;assert(pread(ref,a,n,at)==(ssize_t)n&&fv_read(f,&node,at,b,n)==(i64)n&&!memcmp(a,b,n));at+=n;}
 if(node.size>10){assert(pread(ref,a,7,3)==7&&fv_read(f,&node,3,b,7)==7&&!memcmp(a,b,7));assert(pread(ref,a,7,node.size-7)==7&&fv_read(f,&node,node.size-7,b,20)==7&&!memcmp(a,b,7));}assert(!fv_read(f,&node,node.size,b,1));fv_release(f);assert(!owned);free(f);close(fd);close(ref);printf("PASS independently formatted NTFS: %s entire stream byte-identical, rewind/tail/EOF, O_RDONLY, full release\n",argv[2]);
}
