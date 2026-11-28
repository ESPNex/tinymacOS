/* Actual shared ABI, userspace canonicalizer and mounted-volume normalizer.
 * No syscall/hardware concurrency claim: sc only models a failed home query. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../userspace/ui.h"
#undef sc
#define sc(n,a,b,c,d) (-1L)
#include "../userspace/ui.c"
int vol_normalize(const char*,char[PATHLEN]);
_Static_assert(sizeof(((Dirent*)0)->name)==1021,"wide Dirent ABI");
_Static_assert(sizeof(((Event*)0)->text)==PATHLEN,"path event ABI");
static void agree(const char*input,const char*expected){
 char kernel[PATHLEN],user[PATHLEN];assert(!vol_normalize(input,kernel));assert(!absolutepath(user,"/",input));
 assert(!strcmp(kernel,expected)&&!strcmp(user,expected));
}
int main(void){
 char name[NAMELEN+1],path[PATHLEN+2],expected[PATHLEN],out[PATHLEN];
 memset(name,'a',1020);name[1020]=0;snprintf(path,sizeof path,"/Volumes/disk1s1/%s",name);agree(path,path);
 for(int j=0;j<255;j++)memcpy(name+j*4,"\xf0\x9f\x98\x80",4);name[1020]=0;
 snprintf(path,sizeof path,"/Volumes/disk1s1/%s",name);agree(path,path);
 memset(name,'b',1021);name[1021]=0;snprintf(path,sizeof path,"/%s",name);assert(vol_normalize(path,out)<0&&absolutepath(out,"/",path)<0);
 /* Exact maximum normalized length is valid; one byte more is not. */
 memset(name,'x',1020);name[1020]=0;
 snprintf(expected,sizeof expected,"/%s/%s/abcd",name,name);assert(strlen(expected)==PATHLEN-1);agree(expected,expected);
 snprintf(path,sizeof path,"/%s/%s/abcde",name,name);assert(strlen(path)==PATHLEN);assert(vol_normalize(path,out)<0&&absolutepath(out,"/",path)<0);
 agree("/Volumes//disk1s1/a/.././b/","/Volumes/disk1s1/b");
 snprintf(path,sizeof path,"/Volumes/disk1s1/%s/../proof.dmg",name);agree(path,"/Volumes/disk1s1/proof.dmg");
 assert(!absolutepath(out,"/Volumes/disk1s1",name)&&strlen(out)>1020);
 assert(vol_normalize("relative",out)<0);
 printf("PASS actual wide namespace bounds: PATHLEN=%d NAMELEN=%d Dirent=%zu Event=%zu; 1020-byte UTF-8, exact 2047-byte paths, overflow refusal, relative joins and dot normalization\n",PATHLEN,NAMELEN,sizeof(Dirent),sizeof(Event));
}
