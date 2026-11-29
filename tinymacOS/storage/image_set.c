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
/* Explicit ._ sidecar selection: paired data is opened through the SAME
 * lifetime-owned source API (index 0), never through an unpinned host lookup.
 * Expose a tiny AppleSingle header plus borrowed forks; no payload copy. */
static int double_open(Image8Set*s){
 u8 h[26];if(s->first.file_bytes<26||part_read(s,&s->first,0,h,26))return -1;
 if(s32(h)!=0x00051607u)return 1;
 u32 version=s32(h+4);unsigned count=(unsigned)h[24]*256+h[25];u64 end=26+(u64)count*12,resource=0,length=0;
 if((version!=0x10000u&&version!=0x20000u)||!count||end>s->first.file_bytes||!s->open)return -1;
 for(unsigned j=0;j<count;j++){u8 e[12];if(part_read(s,&s->first,26+(u64)j*12,e,12))return -1;u32 id=s32(e);u64 off=s32(e+4),n=s32(e+8);
  if(off<end||!region(off,n,s->first.file_bytes)||id==1)return -1;
  if(id==2){if(resource||!n)return -1;resource=off;length=n;}
 }
 if(!resource)return -1;
 for(unsigned j=0;j<count;j++){u8 e[12];if(part_read(s,&s->first,26+(u64)j*12,e,12))return -1;u64 off=s32(e+4),n=s32(e+8);if(s32(e)!=2&&n&&off<resource+length&&resource<off+n)return -1;}
 Image8Part*p=s->alloc(s->context,sizeof *p);if(!p)return -1;memset(p,0,sizeof *p);s->first.next=p;s->tail=p;s->count=2;
 if(s->open(s->context,0,&p->handle,&p->file_bytes)||p->file_bytes>0xffffffffull-50||length>0xffffffffull-50-p->file_bytes)return -1;
 s->segmented=2;s->metadata=&s->first;s->metadata_offset=resource;s->metadata_bytes=length;s->data_bytes=p->file_bytes;s->bytes=50+s->data_bytes+length;
 memset(s->footer,0,sizeof s->footer);put32(s->footer,0x00051600u);put32(s->footer+4,0x20000u);s->footer[25]=2;
 put32(s->footer+26,1);put32(s->footer+30,50);put32(s->footer+34,s->data_bytes);put32(s->footer+38,2);put32(s->footer+42,50+s->data_bytes);put32(s->footer+46,length);return 0;
}
/* Raw APFS physical-store pair. The companion index is reserved, and the
 * namespace adapter opens exactly <selected-path>.tier2 through ImageSource.
 * No discovery, no flattening allocation and no readable exabyte-sized gap. */
static u32 fle32(const u8*p){return p[0]|(u32)p[1]<<8|(u32)p[2]<<16|(u32)p[3]<<24;}
static u64 fle64(const u8*p){return fle32(p)|(u64)fle32(p+4)<<32;}
static int fusion_checksum(const u8*b,unsigned n){u64 x=0,y=0,m=0xffffffffull;for(unsigned j=8;j<n;j+=4){x=(x+fle32(b+j))%m;y=(y+x)%m;}u32 lo=m-(x+y)%m,hi=m-(x+lo)%m;return fle32(b)!=lo||fle32(b+4)!=hi;}
static int fusion_open(Image8Set*s){
 u8 first[512];if(s->first.file_bytes<4096||part_read(s,&s->first,0,first,512))return 1;
 if(memcmp(first+32,"NXSB",4)||!(fle64(first+64)&0x100))return 1;
 unsigned block=fle32(first+36);if(block<4096||block>65536||(block&(block-1))||s->first.file_bytes%block||!s->open)return -1;
 Image8Part*p=s->alloc(s->context,sizeof *p);if(!p)return -1;memset(p,0,sizeof *p);s->first.next=p;s->tail=p;s->count=2;
 if(s->open(s->context,IMAGE8_FUSION_TIER2,&p->handle,&p->file_bytes)||p->file_bytes<block||p->file_bytes%block||p->file_bytes>=IMAGE8_FUSION_MARKER)return -1;
 u8*pair=s->alloc(s->context,block*2);if(!pair)return -1;int result=-1;
 if(part_read(s,&s->first,0,pair,block)||part_read(s,p,0,pair+block,block))goto done;
 const u8*a=pair,*b=pair+block;
 if(fusion_checksum(a,block)||fusion_checksum(b,block)||(fle32(a+24)&65535)!=1||(fle32(b+24)&65535)!=1||!fle64(a+16)||!fle64(b+16)||memcmp(b+32,"NXSB",4)||fle32(b+36)!=block||fle64(a+40)!=fle64(b+40)||!(fle64(b+64)&0x100)||memcmp(a+72,b+72,16)||(a[1280]^b[1280])!=128||memcmp(a+1281,b+1281,15))goto done;
 int nonzero=0;for(unsigned j=1280;j<1296;j++)nonzero|=a[j]&(j==1280?127:255);if(!nonzero||!fle64(a+40)||fle64(a+40)>(s->first.file_bytes+p->file_bytes)/block)goto done;
 s->segmented=3;s->data_bytes=s->first.file_bytes;s->bytes=IMAGE8_FUSION_MARKER+p->file_bytes;result=0;
 done:s->free(s->context,pair);return result;
}
int image8_set_open(Image8Set*s,void*ctx,void*first,u64 bytes,int(*open)(void*,u32,void**,u64*),int(*read)(void*,void*,u64,void*,size_t),void(*close)(void*,void*),void*(*alloc)(void*,size_t),void(*free)(void*,void*)){
 if(!s)return -1;memset(s,0,sizeof *s);s->context=ctx;s->open=open;s->read=read;s->close=close;s->alloc=alloc;s->free=free;
 s->first.handle=first;s->first.file_bytes=bytes;s->tail=&s->first;s->count=1;
 if(!first||!read||!close||!alloc||!free)return -1;int paired=fusion_open(s);if(paired<=0)return paired;paired=double_open(s);if(paired<=0)return paired;
 if(bytes<512||part_read(s,&s->first,bytes-512,s->footer,512))return -1;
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
 if(s->segmented==3){
  if(at<s->first.file_bytes)return part_read(s,&s->first,at,out,n);
  if(at<IMAGE8_FUSION_MARKER)return -1;return part_read(s,s->tail,at-IMAGE8_FUSION_MARKER,out,n);
 }
 while(n){size_t take;
  if(s->segmented==2){
   if(at<50){take=MIN((u64)n,50-at);memcpy(out,s->footer+at,take);}
   else if(at-50<s->data_bytes){u64 off=at-50;take=MIN((u64)n,s->data_bytes-off);if(part_read(s,s->tail,off,out,take))return -1;}
   else{u64 off=at-50-s->data_bytes;take=MIN((u64)n,s->metadata_bytes-off);if(part_read(s,&s->first,s->metadata_offset+off,out,take))return -1;}
   at+=take;out=(u8*)out+take;n-=take;continue;
  }
  if(at<s->data_bytes){Image8Part*p=&s->first;while(p&&!(at>=p->first&&at-p->first<p->length))p=p->next;if(!p)return -1;
   take=MIN((u64)n,p->length-(at-p->first));if(part_read(s,p,p->offset+at-p->first,out,take))return -1;
  }else if(at-s->data_bytes<s->metadata_bytes){u64 off=at-s->data_bytes;take=MIN((u64)n,s->metadata_bytes-off);if(part_read(s,s->metadata,s->metadata_offset+off,out,take))return -1;
  }else{u64 off=at-s->data_bytes-s->metadata_bytes;take=MIN((u64)n,512-off);memcpy(out,s->footer+off,take);}
  at+=take;out=(u8*)out+take;n-=take;
 }return 0;
}
