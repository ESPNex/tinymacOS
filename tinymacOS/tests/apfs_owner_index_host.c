/* Audit-local owner index: growth, collisions, conflicts and every page OOM.
 * Includes shipping implementation to exercise actual private data ownership. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../storage/apfs.c"
static long owned,budget=-1;
static void*allocate_index(void*x,size_t n){(void)x;if(!budget)return NULL;if(budget>0)budget--;void*p=calloc(1,n);assert(p);owned++;return p;}
static void release_index(void*x,void*p){(void)x;if(p){assert(owned>0);owned--;free(p);}}
int main(void){
 ForeignIo io={.alloc=allocate_index,.free=release_index};Apfs a={.io=&io};ASealOwners index={0};
 for(u64 j=1;j<=4097;j++){AFile f={.id=j+10000,.stream=j,.size=j*4096,.bsd=0x20};assert(!seal_owner_add_a(&a,&index,j,&f,j*13));}
 assert(owned>1);unsigned found=0,collisions=0;
 for(unsigned b=0;b<256;b++){unsigned n=0;for(ASealOwnerEntry*e=index.bucket[b];e;e=e->next){u64 id=e->owner.stream;assert(id&&id<=4097&&e->owner.file.id==id+10000&&e->owner.encoded==id*13&&e->owner.file.size==id*4096&&e->owner.found&&!e->prepared);n++;found++;}if(n>1)collisions++;}
 assert(found==4097&&collisions>128);
 AFile f={.id=10001,.stream=1,.bsd=0x20};assert(!seal_owner_add_a(&a,&index,1,&f,13));assert(seal_owner_add_a(&a,&index,1,&f,14)<0);f.id++;assert(seal_owner_add_a(&a,&index,1,&f,13)<0);
 long pages=owned;seal_owners_free_a(&a,&index);assert(!owned);
 /* Fail EACH page acquisition, including after many hash collisions and
  * packed-page insertions. Unpublished partial indexes always release. */
 for(long allowed=0;allowed<=pages;allowed++){
  index=(ASealOwners){0};budget=allowed;u64 j;
  for(j=1;j<=4097;j++){AFile v={.id=j,.stream=j};if(seal_owner_add_a(&a,&index,j,&v,0))break;}
  assert((allowed==pages)==(j==4098));seal_owners_free_a(&a,&index);assert(!owned);
 }budget=-1;
 puts("PASS APFS owner index: 4097 distinct streams, packed-page growth, collisions, same-owner merge, conflicting owner/length refusal, EVERY page OOM cleanup; no stream-count cap");return 0;
}
