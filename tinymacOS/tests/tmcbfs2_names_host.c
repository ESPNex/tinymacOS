/* Does the TMCBFS2 core actually apply APFS name rules?
 *
 * The existing core test runs on a 1 TiB image and cannot complete in a
 * sandbox that refuses a 16 TiB sparse file, so this exercises the same code
 * on RAM media and asks only the naming questions.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "tmcbfs2.h"

static u8 *ram;
static u64 blocks = 256;            /* 256 * 16 KiB = 4 MiB, plenty for names */
static int rd(void *x, u64 b, void *p){(void)x;assert(b<blocks);memcpy(p,ram+b*T2_BLOCK,T2_BLOCK);return 0;}
static int wr(void *x, u64 b, const void *p){(void)x;assert(b<blocks);memcpy(ram+b*T2_BLOCK,p,T2_BLOCK);return 0;}
static int fl(void *x){(void)x;return 0;}
static void *al(void *x, size_t n){(void)x;assert(n<=T2_BLOCK+sizeof(T2Entry));return malloc(n);}
static void fr(void *x, void *p){(void)x;free(p);}
static T2Io io(void){return (T2Io){0,blocks,rd,wr,fl,al,fr};}

static int checks, fails;
#define CHECK(c) do{checks++;if(!(c)){fails++;printf("  FAIL %s:%d %s\n",__FILE__,__LINE__,#c);}}while(0)

int main(void){
 ram=calloc(1,blocks*T2_BLOCK);assert(ram);
 Tmc2 c;assert(!tmc2_format(&c,io()));
 u64 id=0;
 T2Entry e;

 puts("== a name that APFS accepts but 47 bytes would have refused");
 {char longname[200];memset(longname,'n',120);strcpy(longname+120,".txt");
  CHECK(tmc2_create(&c,1,longname,T2_FILE,&id)==-1); /* does not fit 48 bytes, refused not truncated */
  char ok[48];memset(ok,'o',46);strcpy(ok+46,"x");
  CHECK(tmc2_create(&c,1,ok,T2_FILE,&id)==0);
  CHECK(!tmc2_stat(&c,id,&e));}

 puts("== case-insensitive lookup: APFS behaviour, not byte equality");
 CHECK(tmc2_create(&c,1,"Readme.txt",T2_FILE,&id)==0);
 CHECK(!tmc2_lookup(&c,1,"readme.txt",&e));
 CHECK(e.key==id);
 CHECK(!tmc2_lookup(&c,1,"README.TXT",&e));

 puts("== a differently-cased twin cannot be created next to it");
 {u64 twin=0;CHECK(tmc2_create(&c,1,"README.TXT",T2_FILE,&twin)==-1);}

 puts("== normalization-insensitive: NFC and NFD are the same entry");
 CHECK(tmc2_create(&c,1,"caf\xc3\xa9",T2_FILE,&id)==0);        /* NFC */
 CHECK(!tmc2_lookup(&c,1,"cafe\xcc\x81",&e));                  /* NFD finds it */
 CHECK(e.key==id);
 {u64 twin=0;CHECK(tmc2_create(&c,1,"cafe\xcc\x81",T2_FILE,&twin)==-1);}

 puts("== the stored form preserves case and normalization as given");
 CHECK(!tmc2_lookup(&c,1,"Readme.txt",&e));
 CHECK(!strcmp(e.name,"Readme.txt"));
 CHECK(!tmc2_lookup(&c,1,"caf\xc3\xa9",&e));
 CHECK(!strcmp(e.name,"caf\xc3\xa9"));   /* still NFC on disk, not folded */

 puts("== APFS refuses what APFS refuses, and so does this core");
 CHECK(tmc2_create(&c,1,"bad\xc0\xaf",T2_FILE,&id)==-1);        /* overlong UTF-8 */
 CHECK(tmc2_create(&c,1,"lone\xed\xa0\x80",T2_FILE,&id)==-1);   /* surrogate */
 CHECK(tmc2_create(&c,1,".",T2_FILE,&id)==-1);
 CHECK(tmc2_create(&c,1,"a/b",T2_FILE,&id)==-1);

 printf("%d checks, %d failures\n",checks,fails);
 tmc2_close(&c);free(ram);
 return fails?1:0;
}
