/* SPDX-License-Identifier: MIT
 * Compare against independent pinned upstream corpus, including cross-chunk
 * periods. Instruments unchanged upstream decoder too, not just the wrapper.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "apple_compression.h"
static size_t cap=131072,largest;static unsigned allocations,fail;
void*image_mem_alloc(size_t n){if(n>largest)largest=n;if(n>cap||++allocations==fail)return NULL;return calloc(1,n);}
void image_mem_free(void*p){free(p);}
void panic(const char*s,u64 a,u64 b){(void)s;(void)a;(void)b;abort();}
void retail_stop(void){abort();}
typedef struct {u8*p;size_t n;} Input;
static int read_at(void*x,u64 off,void*out,size_t n){Input*i=x;if(off>i->n||n>i->n-off)return -1;memcpy(out,i->p+off,n);return 0;}
static Input load(const char*dir,unsigned id,const char*kind){char name[1024];snprintf(name,sizeof name,"%s/%03u-%s",dir,id,kind);FILE*f=fopen(name,"rb");assert(f);fseek(f,0,SEEK_END);long n=ftell(f);assert(n>=0);rewind(f);u8*p=malloc(n+1);assert(p);assert(fread(p,1,n,f)==(size_t)n);fclose(f);return (Input){p,n};}
static int decode(Input*i,size_t size,u64 off,void*out,size_t n){return image8_data_decode(IMAGE8_DATA_LZBITMAP,i,read_at,0,i->n,size,off,out,n);}
int main(int argc,char**argv){assert(argc==2);unsigned cases=0;u8 out[8192];
 for(unsigned id=1;id<=19;id++){
  Input c=load(argv[1],id,"compressed"),plain=load(argv[1],id,"original");
  if(!plain.n){free(c.p);free(plain.p);continue;}
  u8*all=malloc(plain.n);assert(all);assert(!decode(&c,plain.n,0,all,plain.n));assert(!memcmp(all,plain.p,plain.n));free(all);
  u64 offsets[]={0,1,32760,65530,plain.n>sizeof out?plain.n-sizeof out:0};
  for(unsigned k=0;k<sizeof offsets/sizeof offsets[0];k++){u64 at=offsets[k];if(at>=plain.n)continue;size_t n=MIN(sizeof out,plain.n-at);assert(!decode(&c,plain.n,at,out,n));assert(!memcmp(out,plain.p+at,n));}
  size_t original=c.n;c.n--;assert(decode(&c,plain.n,0,out,1)<0);c.n=original;
  c.p[c.n++]=0;assert(decode(&c,plain.n,0,out,1)<0);
  assert(!image8_data_decode(IMAGE8_DATA_LZBITMAP_RESOURCE,&c,read_at,0,c.n,plain.n,0,out,1)&&out[0]==plain.p[0]);c.n--;
  assert(decode(&c,plain.n+1,0,out,1)<0);assert(decode(&c,plain.n-1,0,out,1)<0);
  for(unsigned k=1;k<=4;k++){allocations=0;fail=k;assert(decode(&c,plain.n,0,out,1)<0);}fail=0;
  /* Invalid mutations need not all fail: LZBITMAP has no checksum. They must
   * remain bounded and memory-safe, regardless of their return value. */
  if(c.n<10000){unsigned seed=id;for(unsigned k=0;k<512;k++){seed=seed*1664525+1013904223;size_t at=seed%c.n;u8 saved=c.p[at];c.p[at]^=(seed>>24)|1;(void)decode(&c,plain.n,0,out,1);c.p[at]=saved;}}
  printf("PASS LZBITMAP corpus %03u encoded=%zu decoded=%zu\n",id,c.n,plain.n);cases++;free(c.p);free(plain.p);
 }
 assert(cases>=17&&largest<=131072);printf("PASS LZBITMAP %u nonempty corpus pairs; positional/history, malformed, OOM; max allocation=%zu\n",cases,largest);return 0;
}
