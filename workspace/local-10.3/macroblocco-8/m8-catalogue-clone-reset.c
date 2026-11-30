/* Reset ONLY a private copy of a real GUI-installed fixture to its already
 * verified installer-guest snapshot. Not an installer, never formats media.
 * Keep both original installation snapshots; drop later test-only snapshots.
 */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "tmcbfs2.h"
static int fd;static u64 base;
static int rd(void*x,u64 b,void*p){(void)x;return pread(fd,p,T2_BLOCK,base+b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int wr(void*x,u64 b,const void*p){(void)x;return pwrite(fd,p,T2_BLOCK,base+b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int fl(void*x){(void)x;return fsync(fd);}
static void*al(void*x,size_t n){(void)x;return malloc(n);}
static void fr(void*x,void*p){(void)x;free(p);}
int main(int argc,char**argv){
 assert(argc==4&&!strncmp(argv[1],"/var/tmp/tmc-fs2-install-catalogue-",34));
 fd=open(argv[1],O_RDWR);assert(fd>=0);base=strtoull(argv[2],NULL,10)*512;u64 sectors=strtoull(argv[3],NULL,10);Tmc2 fs;
 assert(!tmc2_mount(&fs,(T2Io){0,sectors/32,rd,wr,fl,al,fr}));
 assert(!tmc2_snapshot_verify(&fs,"Installazione")&&!tmc2_snapshot_verify(&fs,"installer-guest"));
 assert(!tmc2_snapshot_restore(&fs,"installer-guest"));T2Entry e;u64 cookie=0;unsigned removed=0;int rc;
 while((rc=tmc2_snapshots(&fs,&cookie,&e))==1)if(strcmp(e.name,"Installazione")&&strcmp(e.name,"installer-guest")){printf("DROP CLONE-ONLY snapshot %s\n",e.name);assert(!tmc2_snapshot_delete(&fs,e.name));removed++;}
 assert(!rc);cookie=0;unsigned count=0;while((rc=tmc2_snapshots(&fs,&cookie,&e))==1)count++;
 assert(!rc&&count==2&&!tmc2_collect(&fs)&&!tmc2_verify(&fs)&&!tmc2_snapshot_verify(&fs,"installer-guest"));tmc2_close(&fs);close(fd);
 printf("PASS private GUI-install clone reset to verified existing installer snapshot, kept two installation snapshots, removed %u later test snapshots; no format/new account/guest-creation claim\n",removed);return 0;
}
