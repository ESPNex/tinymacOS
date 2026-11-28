/* Actual readall ownership after the wider Process/Event ABI. Other kext
 * functions are garbage-collected; filesystem/heap below are explicit doubles. */
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/kext.c"
static int budget=-1,owned,opened,open_error,stat_error,read_result=8;
void*kmalloc(size_t n){if(!budget)return 0;if(budget>0)budget--;void*p=calloc(1,n);if(p)owned++;return p;}
void kfree(void*p){if(p){assert(owned>0);owned--;free(p);}}
int fs_open(Process*p,const char*path,int write){(void)path;assert(p&&!write&&!opened);if(open_error)return -1;opened=1;return 0;}
int fs_close(Process*p,int fd){assert(p&&fd==0&&opened);opened=0;return 0;}
int fs_stat(const char*path,Dirent*d){(void)path;*d=(Dirent){.size=8};return stat_error?-1:0;}
int fs_read(Process*p,int fd,void*out,int n){assert(p&&opened&&!fd&&n==8);if(read_result>0)memcpy(out,"KEXTFILE",read_result);return read_result;}
int main(void){
 u64 size=0;u8*b=readall("/System/test",&size);assert(b&&size==8&&!memcmp(b,"KEXTFILE",8));kfree(b);assert(!owned&&!opened);
 for(budget=0;budget<2;budget++){int saved=budget;assert(!readall("/System/test",&size)&&!owned&&!opened);budget=saved;}budget=-1;
 open_error=1;assert(!readall("/System/test",&size)&&!owned&&!opened);open_error=0;
 stat_error=1;assert(!readall("/System/test",&size)&&!owned&&!opened);stat_error=0;
 for(read_result=-1;read_result<8;read_result++)assert(!readall("/System/test",&size)&&!owned&&!opened);
 puts("PASS actual kext readall: wide Process is heap-owned; both allocation failures, open/stat/read failures and every short read unwind FD and allocations; exact read retained");
}
