/* SPDX-License-Identifier: MIT
 * Lifetime-owned UDIF segment set. Segment identity/order/geometry are checked
 * before publishing a virtual source. blkx offsets address concatenated data
 * forks, so one compressed stream can cross physical segment boundaries.
 */
#include "image_set.h"
static u32 s32(const u8*p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static u64 s64(const u8*p){return (u64)s32(p)<<32|s32(p+4);}
static void put32(u8*p,u32 v){for(int k=3;k>=0;k--){p[k]=v;v>>=8;}}
static void put64(u8*p,u64 v){put32(p,v>>32);put32(p+4,v);}
static int region(u64 at,u64 n,u64 bytes){return at<=bytes&&n<=bytes-at;}
static int part_read(Image8Set*s,Image8Part*p,u64 at,void*out,size_t n){return !region(at,n,p->file_bytes)?-1:s->read(s->context,p->handle,at,out,n);}
void image8_set_release(Image8Set*s){
 if(!s)return;Image8Part*p=&s->first;while(p){Image8Part*next=p->next;if(p->handle&&s->close)s->close(s->context,p->handle);if(p!=&s->first&&s->free)s->free(s->context,p);p=next;}
 memset(&s->first,0,sizeof s->first);s->tail=s->metadata=NULL;s->bytes=s->data_bytes=0;s->count=0;
}
int image8_set_open(Image8Set*s,void*ctx,void*first,u64 bytes,int(*open)(void*,u32,void**,u64*),int(*read)(void*,void*,u64,void*,size_t),void(*close)(void*,void*),void*(*alloc)(void*,size_t),void(*free)(void*,void*)){
 if(!s)return -1;memset(s,0,sizeof *s);s->context=ctx;s->open=open;s->read=read;s->close=close;s->alloc=alloc;s->free=free;
 s->first.handle=first;s->first.file_bytes=bytes;s->tail=&s->first;s->count=1;
 if(!first||!read||!close||!alloc||!free||bytes<512||part_read(s,&s->first,bytes-512,s->footer,512))return -1;
 u8*h=s->footer;if(memcmp(h,"koly",4)||s32(h+60)<=1){s->bytes=bytes;return 0;}
 if(!open||s32(h+56)!=1)return -1;s->segmented=1;u32 count=s32(h+60);u8 id[16];memcpy(id,h+64,16);
 u64 sectors=s64(h+492),total=0;u32 checksum=s32(h+80),bits=s32(h+84),combined=0;u8 descriptor[512];int metadata=0;
 Image8Part*p=&s->first;
 for(u32 number=1;;number++){
  u8 f[512];if(p->file_bytes<512||part_read(s,p,p->file_bytes-512,f,512))return -1;
  if(memcmp(f,"koly",4)||s32(f+4)!=4||s32(f+8)!=512||s32(f+56)!=number||s32(f+60)!=count||memcmp(f+64,id,16)||s64(f+16)!=total||s64(f+492)!=sectors)return -1;
  p->first=total;p->offset=s64(f+24);p->length=s64(f+32);
  if(!region(p->offset,p->length,p->file_bytes-512)||p->length>IMAGE8_ADDRESS_LIMIT-total)return -1;
  if(s32(f+80)!=checksum||s32(f+84)!=bits||((checksum==2)&&bits!=32))return -1;
  combined=image8_crc_combine(combined,s32(f+88),p->length);total+=p->length;
  u64 xml=s64(f+216),xmln=s64(f+224),rsrc=s64(f+40),rsrcn=s64(f+48);
  if(xmln||rsrcn){
   if(metadata++)return -1;memcpy(descriptor,f,512);s->metadata=p;s->metadata_offset=xmln?xml:rsrc;s->metadata_bytes=xmln?xmln:rsrcn;
   if(!region(s->metadata_offset,s->metadata_bytes,p->file_bytes-512)||s->metadata_offset<p->offset+p->length)return -1;
  }
  if(number==count)break;
  Image8Part*next=alloc(ctx,sizeof *next);if(!next)return -1;memset(next,0,sizeof *next);p->next=next;s->tail=next;s->count++;p=next;
  if(open(ctx,number+1,&p->handle,&p->file_bytes))return -1;
 }
 if(!metadata||!total||total>IMAGE8_ADDRESS_LIMIT-512||s->metadata_bytes>IMAGE8_ADDRESS_LIMIT-total-512)return -1;
 s->data_bytes=total;s->bytes=total+s->metadata_bytes+512;memcpy(h,descriptor,512);
 put64(h+16,0);put64(h+24,0);put64(h+32,total);put32(h+56,1);put32(h+60,1);
 put32(h+80,checksum);put32(h+84,bits);put32(h+88,combined);
 if(s64(h+224)){put64(h+216,total);put64(h+40,0);put64(h+48,0);}else{put64(h+40,total);put64(h+216,0);}
 return 0;
}
int image8_set_read(Image8Set*s,u64 at,void*out,size_t n){
 if(!s||!out||!region(at,n,s->bytes))return -1;if(!s->segmented)return part_read(s,&s->first,at,out,n);
 while(n){size_t take;
  if(at<s->data_bytes){Image8Part*p=&s->first;while(p&&!(at>=p->first&&at-p->first<p->length))p=p->next;if(!p)return -1;
   take=MIN((u64)n,p->length-(at-p->first));if(part_read(s,p,p->offset+at-p->first,out,take))return -1;
  }else if(at-s->data_bytes<s->metadata_bytes){u64 off=at-s->data_bytes;take=MIN((u64)n,s->metadata_bytes-off);if(part_read(s,s->metadata,s->metadata_offset+off,out,take))return -1;
  }else{u64 off=at-s->data_bytes-s->metadata_bytes;take=MIN((u64)n,512-off);memcpy(out,s->footer+off,take);}
  at+=take;out=(u8*)out+take;n-=take;
 }return 0;
}
