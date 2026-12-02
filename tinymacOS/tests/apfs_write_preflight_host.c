/* Inspection-only APFS write-profile gate. Authored structural fixture only;
 * no filesystem write is permitted or tested by this helper. */
#define main ordinary_apple_main
#include "apple_volumes_host.c"
#undef main
static int write_calls,flush_calls;
static int spy_write(void*x,u64 at,u32 n,const void*p){(void)x;(void)at;(void)n;(void)p;write_calls++;return -1;}
static int spy_flush(void*x){(void)x;flush_calls++;return -1;}
int main(int argc,char**argv){
 assert(argc==3);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));bytes=st.st_size;
 ForeignIo io={.sectors=bytes/512,.logical_bytes=512,.read=read_blocks,.write=spy_write,.flush=spy_flush,.alloc=allocate,.free=release};
 if(!strcmp(argv[2],"readonly"))io.write=NULL;
 const char*volume=!strcmp(argv[2],"allow")||!strcmp(argv[2],"readonly")?"/Test APFS":"/Volume 1";
 int r=apfs_volume_write_preflight(&io,volume);
 if(!strcmp(argv[2],"allow"))assert(r==FOREIGN_OK);else assert(r!=FOREIGN_OK);
 assert(write_calls==0&&flush_calls==0&&!allocations);
 if(!strcmp(argv[2],"allow"))assert(apfs_volume_write_preflight(&io,"/Test APFS/hello.txt")==FOREIGN_INVALID);
 assert(write_calls==0&&flush_calls==0&&!allocations);
 close(input);puts("PASS APFS preflight policy and zero source writes");return 0;
}
