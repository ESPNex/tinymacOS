/* SPDX-License-Identifier: MIT
 * Versioned canonical decomposition/combining order and case mapping.
 * Unicode 3.2 HFS decomposition exceptions follow TN1150; APFS uses Unicode 9.
 * HFS folding uses the TN1150 FastUnicodeCompare table after decomposition,
 * not contemporary Unicode lowercase. No names are truncated or rewritten.
 */
#include "apple_unicode.h"
#include "unicode_data.h"
#include "hfs_fuc_data.h"
static u32 hfs_fuc(u32 c){if(c>0xffff)return c;u32 off=hfs_fuc_table[c>>8];return off?hfs_fuc_table[off+(c&255)]:c;}
static const UNMap*umap(const UNMap*t,size_t n,u32 c){size_t lo=0,hi=n;while(lo<hi){size_t m=lo+(hi-lo)/2;if(t[m].code<c)lo=m+1;else hi=m;}return lo<n&&t[lo].code==c?t+lo:NULL;}
static unsigned uclass(const UNClass*t,size_t n,u32 c){size_t lo=0,hi=n;while(lo<hi){size_t m=lo+(hi-lo)/2;if(t[m].code<c)lo=m+1;else hi=m;}return lo<n&&t[lo].code==c?t[lo].value:0;}
static int uchar(const u8**p,u32*out){
 unsigned c=*(*p)++;if(c<128){*out=c;return c?0:-1;}unsigned more;u32 min;
 if(c>=0xc2&&c<=0xdf){more=1;c&=31;min=128;}else if(c>=0xe0&&c<=0xef){more=2;c&=15;min=2048;}else if(c>=0xf0&&c<=0xf4){more=3;c&=7;min=65536;}else return -1;
 while(more--){unsigned d=*(*p)++;if((d&0xc0)!=0x80)return -1;c=c*64+(d&63);}
 if(c<min||c>0x10ffff||(c>=0xd800&&c<=0xdfff))return -1;*out=c;return 0;
}
static int normalize(const char*name,u32*out,size_t capacity,size_t*count,int mode){
 int hfs=mode==APPLE_NAME_HFS_NORMAL||mode==APPLE_NAME_HFS_FOLD,fold=mode==APPLE_NAME_HFS_FOLD||mode==APPLE_NAME_APFS_FOLD;
 const UNMap*map=hfs?hfs_normal:(fold?apfs_folded:apfs_normal);
 size_t maps=hfs?COUNT(hfs_normal):(fold?COUNT(apfs_folded):COUNT(apfs_normal));
 const u32*data=hfs?hfs_normal_data:(fold?apfs_folded_data:apfs_normal_data);
 const UNClass*classes=hfs?hfs_classes:apfs_classes;size_t nc=hfs?COUNT(hfs_classes):COUNT(apfs_classes),n=0;
 for(const u8*p=(const u8*)name;*p;){u32 c,hangul[3];if(uchar(&p,&c))return -1;
  const u32*sequence=&c;unsigned length=1;const UNMap*m=umap(map,maps,c);
  if(c>=0xac00&&c<0xd7a4){u32 s=c-0xac00;hangul[0]=0x1100+s/588;hangul[1]=0x1161+(s%588)/28;hangul[2]=0x11a7+s%28;sequence=hangul;length=s%28?3:2;}
  else if(m){sequence=data+m->offset;length=m->count;}
  if(length>capacity-n)return -1;
  for(unsigned j=0;j<length;j++){
   u32 value=sequence[j];unsigned cc=uclass(classes,nc,value);size_t at=n;
   if(cc)while(at){unsigned previous=uclass(classes,nc,out[at-1]);if(!previous||previous<=cc)break;out[at]=out[at-1];at--;}
   out[at]=value;n++;
  }
 }
 /* HFS canonical order precedes FastUnicodeCompare. Folding U+0345 turns a
  * combining mark into a starter; sorting after folding would change names. */
 if(hfs&&fold){size_t used=0;for(size_t j=0;j<n;j++){u32 c=hfs_fuc(out[j]);if(c)out[used++]=c;}n=used;}
 *count=n;return 0;
}
int apple_name_hash22(ForeignIo*i,const char*name,int mode,u32*out){
 if(!i||!i->alloc||!i->free||!name||!out||(mode!=APPLE_NAME_APFS_NORMAL&&mode!=APPLE_NAME_APFS_FOLD))return -1;
 size_t bytes=strlen(name);if(bytes>1021||bytes>~(size_t)0/16)return -1;u32*points=i->alloc(i->context,MAX(bytes,(size_t)1)*4*sizeof *points);if(!points)return -1;size_t count=0;int result=-1;
 if(normalize(name,points,MAX(bytes,(size_t)1)*4,&count,mode))goto done;u32 crc=~0u;
 for(size_t j=0;j<count;j++)for(unsigned k=0;k<4;k++){crc^=(points[j]>>(k*8))&255;for(unsigned bit=0;bit<8;bit++)crc=(crc>>1)^(0x82f63b78u&-(crc&1));}
 /* APFS stores the CRC-32C register as-is after the last byte: no final
  * complement. Folded/complemented variants sort names to a different order
  * than Apple's writer, which makes every dentry key unreadable. */
 *out=crc&0x003fffffu;result=0;
done:i->free(i->context,points);return result;
}
int apple_name_equal(ForeignIo*i,const char*a,const char*b,int mode){
 if(!i||!i->alloc||!i->free||!a||!b||mode<APPLE_NAME_EXACT||mode>APPLE_NAME_APFS_FOLD)return -1;for(const u8*p=(const u8*)a;*p;){u32 c;if(uchar(&p,&c))return -1;}
 for(const u8*p=(const u8*)b;*p;){u32 c;if(uchar(&p,&c))return -1;}
 if(mode==APPLE_NAME_EXACT||eq(a,b))return eq(a,b);
 size_t an=strlen(a),bn=strlen(b);an=MAX(an,1);bn=MAX(bn,1);if(an>~(size_t)0/16||bn>~(size_t)0/16)return -1;
 u32*aa=i->alloc(i->context,an*16),*bb=i->alloc(i->context,bn*16);int result=-1;size_t ac,bc;
 if(!aa||!bb)goto done;
 if(normalize(a,aa,an*4,&ac,mode)||normalize(b,bb,bn*4,&bc,mode))goto done;
 result=ac==bc&&!memcmp(aa,bb,ac*sizeof *aa);
done:if(aa)i->free(i->context,aa);if(bb)i->free(i->context,bb);return result;
}
