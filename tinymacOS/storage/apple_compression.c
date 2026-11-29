/* SPDX-License-Identifier: MIT
 * Original positional decmpfs carrier reader shared by HFS+ and APFS.
 * Parses byte layouts, never casts untrusted disk data to host structures.
 * Data/resource carriers remain independent of the OS directory-name ABI.
 */
#include "apple_compression.h"
#include "image8.h"
/* Standalone ordinary-filesystem fixtures may omit the codec object. The
 * product always links it; compressed reads must fail, never return garbage. */
extern int image8_data_decode(u32,void*,int(*)(void*,u64,void*,size_t),u64,u64,u64,u64,void*,size_t) __attribute__((weak));
static u32 cl4(const u8*p){return p[0]|(u32)p[1]<<8|(u32)p[2]<<16|(u32)p[3]<<24;}
static u64 cl8(const u8*p){return cl4(p)|(u64)cl4(p+4)<<32;}
static u32 cb4(const u8*p){return (u32)p[0]<<24|(u32)p[1]<<16|(u32)p[2]<<8|p[3];}
static int crange(u64 a,u64 n,u64 size){return a<=size&&n<=size-a;}
int apple_compressed_info(const AppleCompressed*c,u32*type,u64*size){
 u8 h[16];if(!c||!c->attribute||!type||!size||c->attribute(c->context,0,h,sizeof h,NULL)!=sizeof h||cl4(h)!=0x636d7066u)return -1;
 *type=cl4(h+4);*size=cl8(h+8);return 0;
}
typedef struct {const AppleCompressed*c;AppleAttributeRead read;} Carrier;
static int carrier_read(void*x,u64 at,void*out,size_t n){Carrier*c=x;return c->read(c->c->context,at,out,n,NULL)==(i64)n?0:-1;}
static int block_read(Carrier*c,u32 type,u64 at,u64 encoded,u64 decoded,u64 off,void*out,size_t n){
 if(!encoded||off>decoded||n>decoded-off)return -1;u8 first;if(carrier_read(c,at,&first,1))return -1;
 int raw=type==1||((type==13||type==14)&&(first&15)==15)||(type==3&&(first&15)==15)||(type==7&&first==6)||type==9;
 unsigned prefix=raw&&type!=1;
 if(type==9&&first!=0xcc)return -1;
 if(raw){if(encoded-prefix!=decoded)return -1;return carrier_read(c,at+prefix+off,out,n);}
 u32 codec=type==3?IMAGE8_ZLIB:type==7?IMAGE8_DATA_LZVN:type==11?IMAGE8_LZFSE:type==13?IMAGE8_DATA_LZBITMAP:type==14?IMAGE8_DATA_LZBITMAP_RESOURCE:0;
 if(!codec||!image8_data_decode)return -1;
 return image8_data_decode(codec,c,carrier_read,at,encoded,decoded,off,out,n);
}
i64 apple_compressed_read(const AppleCompressed*c,u64 off,void*out,size_t n){
 if(n&&!out)return -1;u32 type;u64 size,attribute_size;
 if(apple_compressed_info(c,&type,&size)||c->attribute(c->context,0,NULL,0,&attribute_size)||attribute_size<16)return -1;
 if(off>=size)return 0;n=MIN((u64)n,size-off);if(!n)return 0;
 Carrier carrier={c,c->attribute};
 if(type==1||type==3||type==7||type==9||type==11||type==13)return block_read(&carrier,type,16,attribute_size-16,size,off,out,n)?-1:(i64)n;
 if(type!=4&&type!=8&&type!=10&&type!=12&&type!=14)return -1;
 carrier.read=c->resource;u64 resource_size;
 if(!carrier.read||carrier.read(c->context,0,NULL,0,&resource_size))return -1;
 u64 blocks=size/65536+!!(size%65536),table=0,table_end=0,data_end=resource_size;u8 h[24];
 if(type==4){
  if(resource_size<16||carrier_read(&carrier,0,h,16))return -1;
  u64 data=cb4(h),bytes=cb4(h+8);if(!crange(data,bytes,resource_size)||bytes<8)return -1;
  data_end=data+bytes;table=data+4;
  if(carrier_read(&carrier,table,h,4)||cl4(h)!=blocks||blocks>(data_end-table-4)/8)return -1;table_end=table+4+blocks*8;
 }else{
  if(blocks>(resource_size/4)-!!(resource_size>=4)||resource_size<8||carrier_read(&carrier,0,h,4))return -1;
  table_end=(blocks+1)*4;if(cl4(h)!=table_end)return -1;
 }
 size_t done=0;
 while(done<n){
  u64 position=off+done,index=position/65536,within=position%65536,at,encoded;
  if(type==4){
   if(carrier_read(&carrier,table+4+index*8,h,8))return -1;
   u64 relative=cl4(h);encoded=cl4(h+4);if(relative>data_end-table)return -1;at=table+relative;
  }else{
   if(carrier_read(&carrier,index*4,h,8))return -1;at=cl4(h);u64 end=cl4(h+4);if(end<at)return -1;encoded=end-at;
  }
  u64 decoded=MIN((u64)65536,size-index*65536);size_t take=MIN((u64)(n-done),decoded-within);
  if(at<table_end||!crange(at,encoded,data_end)||!take||block_read(&carrier,type==4?3:type==14?14:type-1,at,encoded,decoded,within,(u8*)out+done,take))return -1;
  done+=take;
 }return done;
}
