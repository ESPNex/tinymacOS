/* SPDX-License-Identifier: MIT
 * Runtime Image4 verification with three simultaneously pinned immutable
 * sources and a private supervisor stack. No device is published and no
 * source is written. hdiutil checksum verification is a separate operation.
 */
#include "../kernel/k.h"
#include "image4.h"
#include "image8.h"
#include "foreign_volume.h"
#include "image_source.h"
#include "image_memory.h"
#define IMAGE4_STACK_BYTES 65536u
typedef struct {ImageSource*source[3];u64 size[3];u8*manifest,*seal,*scratch;Image4Request*request;u64 now;
 u8*cache[4];u64 at[4];unsigned used[4],age[4];
} Image4Job;
extern i64 image_source_stack_call(void*,i64(*)(void*),void*);
static int image4_blocks(void*context,u64 sector,u32 blocks,void*out){
 Image4Job*j=context;if(sector>j->size[0]/512||blocks>j->size[0]/512-sector)return -1;
 u64 off=sector*512;size_t n=(size_t)blocks*512;u8*p=out;
 /* The full seal audit revisits authenticated FS-tree nodes while relating
  * compressed resource streams to their owners. Reuse a bounded working set
  * ONLY while these three sources remain pinned/frozen. Failed fills remain
  * invalid; neither expected hashes nor validation results are cached. */
 while(n){
  unsigned slot=4;for(unsigned k=0;k<4;k++)if(j->used[k]&&off>=j->at[k]&&off-j->at[k]<j->used[k]){slot=k;break;}
  if(slot==4){
   slot=0;for(unsigned k=0;k<4;k++){if(!j->used[k]){slot=k;break;}if(j->age[k]>j->age[slot])slot=k;}
   u64 at=off&~65535ull;unsigned want=MIN(65536ull,j->size[0]-at);j->used[slot]=0;
   if(image_source_read(j->source[0],at,j->cache[slot],want))return -1;j->at[slot]=at;j->used[slot]=want;
  }
  for(unsigned k=0;k<4;k++)if(k!=slot&&j->used[k]&&j->age[k]<4)j->age[k]++;j->age[slot]=0;
  unsigned at=off-j->at[slot];size_t take=MIN(n,j->used[slot]-at);memcpy(p,j->cache[slot]+at,take);off+=take;p+=take;n-=take;
 }return 0;
}
static void*image4_alloc(void*context,size_t n){(void)context;return image_mem_alloc(n);}
static void image4_free(void*context,void*p){(void)context;image_mem_free(p);}
static i64 image4_job(void*context){
 Image4Job*j=context;
 if(image_source_read(j->source[1],0,j->manifest,j->size[1])||image_source_read(j->source[2],0,j->seal,j->size[2]))return -1;
 ForeignIo io={.context=j,.sectors=j->size[0]/512,.logical_bytes=512,.read=image4_blocks,.alloc=image4_alloc,.free=image4_free};ApfsSealReport report;
 if(apfs_volume_verify_image4(&io,"/AppCryptex",j->manifest,j->size[1],j->seal,j->size[2],j->request->policy,j->now,j->scratch,65536,&report))return -1;
 j->request->hash_segments=report.hash_segments;j->request->data_bytes=report.data_bytes;j->request->authenticated=1;return 0;
}
int fs_image4_verify(Process*p,Image4Request*q){
 if(!p||!q)return -1;q->authenticated=0;q->hash_segments=q->data_bytes=0;
 strset(q->message,"Image4 non verificato: policy, firma, payload, sigillo, I/O o risorse non validi.",sizeof q->message);
 if(q->policy!=IMAGE4_POLICY_J180D_22G74||q->image[sizeof q->image-1]||q->manifest[sizeof q->manifest-1]||q->seal[sizeof q->seal-1]||q->image[0]!='/'||q->manifest[0]!='/'||q->seal[0]!='/')return -1;
 u32 flags;rec_lock(&fs_gate,&flags);int result=-1;void*stack=NULL;Image4Job*j=image_mem_alloc(sizeof *j);
 if(!j)goto done;memset(j,0,sizeof *j);j->request=q;
 const char*paths[]={q->image,q->manifest,q->seal};
 for(unsigned k=0;k<3;k++){
  Dirent e;if(fs_stat(paths[k],&e)||e.dir||!e.size)goto done;
  if((!k&&(e.size%512||e.size<4096||e.size>IMAGE8_ADDRESS_LIMIT))||(k==1&&e.size>IMAGE4_MAX_MANIFEST)||(k==2&&e.size>4096))goto done;
  j->size[k]=e.size;j->source[k]=image_source_open(p,paths[k],e.size);if(!j->source[k])goto done;
 }
 j->manifest=image_mem_alloc(j->size[1]);j->seal=image_mem_alloc(j->size[2]);j->scratch=image_mem_alloc(65536);stack=image_mem_alloc(IMAGE4_STACK_BYTES);
 if(!j->manifest||!j->seal||!j->scratch||!stack)goto done;
 for(unsigned k=0;k<4;k++){j->cache[k]=image_mem_alloc(65536);if(!j->cache[k])goto done;}
 SysInfo now={0};rtc(&now);j->now=(u64)now.year*10000000000ull+(u64)now.month*100000000ull+(u64)now.day*1000000ull+(u64)now.hour*10000+(u64)now.minute*100+now.second;
 result=(int)image_source_stack_call((u8*)stack+IMAGE4_STACK_BYTES,image4_job,j);
 if(!result)strset(q->message,"Image4 Apple verificato: catena, policy j180dap-22G74, payload e sigillo APFS completi.",sizeof q->message);
 done:
 if(j){for(unsigned k=0;k<3;k++)image_source_close(j->source[k]);for(unsigned k=0;k<4;k++)image_mem_free(j->cache[k]);image_mem_free(j->manifest);image_mem_free(j->seal);image_mem_free(j->scratch);image_mem_free(j);}image_mem_free(stack);
 if(result){q->authenticated=0;q->hash_segments=q->data_bytes=0;}rec_unlock(&fs_gate,flags);return result;
}
