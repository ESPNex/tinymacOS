/* APFS staged-write ordering and failure injection on a disposable memory disk. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../storage/apfs.c"
typedef struct {u8 disk[16*4096];u64 written[16];unsigned nwrites,nflush;int fail_write,fail_flush,partial;} Fake;
static int fake_write(void*x,u64 at,u32 count,const void*p){
 Fake*f=x;unsigned call=++f->nwrites;u64 off=at*512,n=(u64)count*512;assert(off+n<=sizeof f->disk);f->written[call-1]=at;
 if(f->fail_write==(int)call){if(f->partial)memcpy(f->disk+off,p,n/2);return -1;}memcpy(f->disk+off,p,n);return 0;
}
static int fake_flush(void*x){Fake*f=x;return ++f->nflush==f->fail_flush?-1:0;}
static void*fake_alloc(void*x,size_t n){(void)x;return malloc(n);}
static void fake_free(void*x,void*p){(void)x;free(p);}
static int stage_sample(ApfsTx*t,const u8 blocks[5][4096]){
 return tx_stage_a(t,APFS_TX_FILE_DATA,4,blocks[0])||tx_stage_a(t,APFS_TX_METADATA,5,blocks[1])||
  tx_stage_a(t,APFS_TX_CHECKPOINT_DATA,6,blocks[2])||tx_stage_a(t,APFS_TX_CHECKPOINT_MAP,7,blocks[3])||
  tx_stage_a(t,APFS_TX_PUBLISH,0,blocks[4]);
}
static void setup(Fake*f,ForeignIo*io,Apfs*a){memset(f,0,sizeof *f);memset(f->disk,0x19,4096);memset(f->disk+4096,0x2a,4096);
 *io=(ForeignIo){.context=f,.sectors=16*8,.logical_bytes=512,.write=fake_write,.flush=fake_flush,.alloc=fake_alloc,.free=fake_free};
 *a=(Apfs){.io=io,.block=4096,.blocks=16,.xid=1,.container_xid=1};}
static void exercise(int fw,int ff,int partial){
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);f.fail_write=fw;f.fail_flush=ff;f.partial=partial;
 u8 payload[5][4096];for(unsigned j=0;j<5;j++)memset(payload[j],0x40+j,4096);
 memset(payload[4],0,4096);aw64(payload[4]+8,1);aw64(payload[4]+16,2);aw32(payload[4]+24,1);memcpy(payload[4]+32,"NXSB",4);aw32(payload[4]+36,4096);aw64(payload[4]+40,16);aw64(payload[4]+64,2);checksum_set_a(payload[4],4096);
 ApfsTx t;assert(!tx_begin_a(&t,&a,8));assert(!stage_sample(&t,payload));int result=tx_commit_a(&t);
 if(fw||ff){if(fw==5||ff==3)assert(result==APFS_TX_UNCERTAIN);else assert(result==APFS_TX_FAILED);}
 else{assert(!result&&t.committed);assert(f.nwrites==5&&f.nflush==3);assert(f.written[0]==32&&f.written[1]==40&&f.written[2]==48&&f.written[3]==56&&f.written[4]==0);assert(!memcmp(f.disk,payload[4],4096));}
 if((fw&&fw<5)||(ff&&ff<3))assert(f.disk[0]==0x19);assert(f.disk[4096]==0x2a);
 if(fw==5&&partial)assert(memcmp(f.disk,payload[4],4096)!=0);
 if(ff==3)assert(!memcmp(f.disk,payload[4],4096));
 tx_dispose_a(&t);
}
int main(void){
 for(int n=1;n<=5;n++)exercise(n,0,n==5);
 for(int n=1;n<=3;n++)exercise(0,n,0);
 Fake f;ForeignIo io;Apfs a;setup(&f,&io,&a);u8 b[4096]={0};ApfsTx t;assert(!tx_begin_a(&t,&a,2));
 assert(!tx_stage_a(&t,APFS_TX_CHECKPOINT_MAP,3,b));assert(tx_commit_a(&t)==APFS_TX_FAILED);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 setup(&f,&io,&a);a.fusion=1;assert(tx_begin_a(&t,&a,2)<0);assert(!f.nwrites&&!f.nflush);
 setup(&f,&io,&a);assert(!tx_begin_a(&t,&a,2));assert(tx_stage_a(&t,APFS_TX_PUBLISH,0,b)<0);assert(!f.nwrites&&!f.nflush);tx_dispose_a(&t);
 puts("PASS APFS staged COW transaction: data/metadata/map/publish ordering and all write/flush failure boundaries");
}
