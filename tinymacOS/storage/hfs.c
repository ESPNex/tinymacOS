/* SPDX-License-Identifier: MIT
 * Native, strictly read-only HFS/HFS+/HFSX catalogue and data-fork reader.
 * On-disk structures are decoded bytewise; no host ABI/packed-struct trust.
 * Supports embedded HFS+ wrappers, data/resource forks and extent overflow.
 * Resolves file hardlinks and volume-contained symlinks. Replays committed internal journals into a
 * read-only positional overlay; resolves contained Finder AliasRecord v2 CNIDs. Directory hardlinks use the private dir_ inode catalogue. Decmpfs uses
 * shared positional attribute/resource carriers, including overflow extents. Such special-file reads fail
 * explicitly, rather than returning an apparently empty or unrelated file.
 */
#include "foreign_volume.h"
#include "abi.h"
#include "foreign_path.h"
#include "apple_compression.h"
#include "apple_unicode.h"
static u16 hb2(const u8*p){return (u16)p[0]<<8|p[1];}
static u32 hb4(const u8*p){return (u32)hb2(p)<<16|hb2(p+2);}
static u64 hb8(const u8*p){return (u64)hb4(p)<<32|hb4(p+4);}
typedef struct {u32 start,count;} HExtent;
typedef struct {u64 size;u32 id,blocks;unsigned n;u8 type;HExtent e[8];} HFork;
typedef struct {u16 size,depth;u32 first,last,nodes,root;HFork*fork;u8*buffer;} HTree;
typedef struct {
 ForeignIo*io;u64 base,bytes,alloc;u32 block,blocks,created,signature;int plus,sensitive;
 struct HJournal*journal;HFork catalogue,extents,attributes;HTree cat,ext,attr;u8*nodes;u64 bootstrap[32];unsigned bootstrap_depth;
} Hfs;
typedef struct {u32 id,reference,created;u64 size;int dir,special,symlink,hardlink,private_data,compressed,alias;HFork data,resource;char name[1021];} HFile;
static int hread_io(ForeignIo*i,u64 at,void*p,size_t n){
 if(!i||!i->read||i->sectors>~(u64)0/512||at>i->sectors*512||n>i->sectors*512-at)return -1;
 while(n){unsigned part=at%512,take=MIN(n,512-part);u8 b[512];
  if(!part&&n>=512){unsigned blocks=MIN((u64)128,n/512);take=blocks*512;if(i->read(i->context,at/512,blocks,p))return -1;}
  else{if(i->read(i->context,at/512,1,b))return -1;memcpy(p,b+part,take);}
  at+=take;p=(u8*)p+take;n-=take;
 }return 0;
}
#include "hfs_journal_ro.h"
static int hread(Hfs*h,u64 at,void*p,size_t n){return hj_read(h,at,p,n);}
static int extents_valid(Hfs*h,const HExtent*e,unsigned n,u64*count){
 u64 total=0;int ended=0;for(unsigned j=0;j<n;j++){
  if(!e[j].count){if(e[j].start)return -1;ended=1;continue;}
  if(ended||e[j].start>=h->blocks||e[j].count>h->blocks-e[j].start)return -1;
  total+=e[j].count;
 }if(count)*count=total;return 0;
}
static int forkplus(Hfs*h,HFork*f,const u8*p,u32 id){
 memset(f,0,sizeof *f);f->size=hb8(p);f->blocks=hb4(p+12);f->id=id;f->n=8;
 for(unsigned j=0;j<8;j++)f->e[j]=(HExtent){hb4(p+16+j*8),hb4(p+20+j*8)};
 u64 embedded;if(f->blocks>h->blocks||f->size>(u64)f->blocks*h->block||extents_valid(h,f->e,8,&embedded)||embedded>f->blocks)return -1;return 0;
}
static int forkclassic(Hfs*h,HFork*f,const u8*p,u64 size,u32 id){
 memset(f,0,sizeof *f);f->size=size;f->id=id;f->n=3;f->blocks=(size+h->block-1)/h->block;
 for(unsigned j=0;j<3;j++)f->e[j]=(HExtent){hb2(p+j*4),hb2(p+2+j*4)};
 return size>(u64)h->blocks*h->block||extents_valid(h,f->e,3,NULL)?-1:0;
}
static int forkread(Hfs*,HFork*,u64,void*,size_t,int);
static int recordh(HTree*t,unsigned index,const u8**p,unsigned*n){
 u8*b=t->buffer;unsigned count=hb2(b+10);if(index>=count||count>(t->size-14)/2-1)return -1;
 unsigned at=hb2(b+t->size-2*(index+1)),end=hb2(b+t->size-2*(index+2));
 if(at<14||end<at||end>t->size-2*(count+1))return -1;*p=b+at;*n=end-at;return 0;
}
static int tree_init(Hfs*h,HTree*t,HFork*f,u8*buffer,int overflow){
 u8 b[64];if(f->size<512||forkread(h,f,0,b,sizeof b,overflow)||b[8]!=1||b[9]||hb2(b+10)<3)return -1;
 unsigned size=hb2(b+32);if(size<512||size>32768||(size&(size-1))||f->size<size)return -1;
 t->size=size;t->depth=hb2(b+14);t->root=hb4(b+16);t->first=hb4(b+24);t->last=hb4(b+28);t->nodes=hb4(b+36);t->fork=f;t->buffer=buffer;
 if(!t->nodes||t->nodes>f->size/size||t->depth>32||t->first>=t->nodes||t->last>=t->nodes||t->root>=t->nodes)return -1;
 /* Empty B-trees are allowed, but cannot claim a non-empty leaf chain. */
 if(!t->depth&&(t->first||t->last||t->root||hb4(b+20)))return -1;
 if(forkread(h,f,0,buffer,size,overflow))return -1;const u8*header;unsigned n;
 if(recordh(t,0,&header,&n)||header!=buffer+14||n<106)return -1;return 0;
}
/* All iteration is monotonic through the linked leaf catalogue, bounded by
 * declared nodes and checked backlinks. A corrupt/cyclic chain fails closed. */
static int scan_h(Hfs*h,HTree*t,int overflow,int(*visit)(Hfs*,const u8*,unsigned,void*),void*arg){
 if(!t->depth)return 0;u32 node=t->first,previous=0;
 for(u32 steps=0;steps<t->nodes;steps++){
  if(!node||node>=t->nodes||forkread(h,t->fork,(u64)node*t->size,t->buffer,t->size,overflow)||t->buffer[8]!=255||t->buffer[9]!=1||hb4(t->buffer+4)!=previous)return -1;
  unsigned count=hb2(t->buffer+10);u32 next=hb4(t->buffer);if(!count||count>(t->size-14)/2-1)return -1;
  for(unsigned k=0;k<count;k++){const u8*p;unsigned n;if(recordh(t,k,&p,&n))return -1;int r=visit(h,p,n,arg);if(r)return r;}
  if(!next)return node==t->last?0:-1;previous=node;node=next;
 }return -1;
}
typedef struct {u32 id;u64 block;HExtent e[8];unsigned n;u64 first;int found;u8 type;} Overflow;
static int overflow_record(Hfs*h,const u8*p,unsigned n,void*arg){
 Overflow*x=arg;unsigned key=h->plus?12:8,entries=h->plus?8:3,unit=h->plus?8:4;
 if(n<key+entries*unit)return -1;
 unsigned keylen=h->plus?hb2(p):p[0];if(keylen!=(h->plus?10:7))return -1;
 unsigned type=h->plus?p[2]:p[1];u32 id=h->plus?hb4(p+4):hb4(p+2);u64 start=h->plus?hb4(p+8):hb2(p+6);
 if(type!=x->type||id!=x->id||start>x->block)return 0;
 HExtent e[8]={0};for(unsigned j=0;j<entries;j++)e[j]=h->plus?(HExtent){hb4(p+key+j*8),hb4(p+key+j*8+4)}:(HExtent){hb2(p+key+j*4),hb2(p+key+j*4+2)};
 u64 blocks;if(extents_valid(h,e,entries,&blocks)||!blocks||start+blocks>h->blocks)return -1;
 if(x->block-start>=blocks)return 0;if(x->found)return -1;x->found=1;x->first=start;x->n=entries;memcpy(x->e,e,sizeof e);return 1;
}
static int forkread(Hfs*h,HFork*f,u64 at,void*p,size_t n,int overflow){
 if(at>f->size||n>f->size-at)return -1;
 while(n){u64 block=at/h->block,relative=block;HExtent extent={0};
  for(unsigned j=0;j<f->n;j++){if(relative<f->e[j].count){extent=f->e[j];break;}relative-=f->e[j].count;}
  if(!extent.count){
   /* The extents file can have overflow extents too. Bootstrap through its
    * already addressable leaf prefix; reject genuine dependency cycles, not
    * every file fragmented beyond the volume-header extent records. */
   if(!h->ext.nodes)return -1;int self=overflow&&f->id==3;
   if(self){if(h->bootstrap_depth>=COUNT(h->bootstrap))return -1;for(unsigned j=0;j<h->bootstrap_depth;j++)if(h->bootstrap[j]==block)return -1;h->bootstrap[h->bootstrap_depth++]=block;}
   Overflow x={.id=f->id,.block=block,.type=f->type};HTree tree=h->ext;
   /* A nested bootstrap must not overwrite a partially fetched outer node. */
   if(self){tree.buffer=h->io->alloc(h->io->context,tree.size);if(!tree.buffer){h->bootstrap_depth--;return -1;}}
   int status=scan_h(h,&tree,1,overflow_record,&x);
   if(self){h->io->free(h->io->context,tree.buffer);h->bootstrap_depth--;}if(status<0||!x.found)return -1;relative=block-x.first;
   for(unsigned j=0;j<x.n;j++){if(relative<x.e[j].count){extent=x.e[j];break;}relative-=x.e[j].count;}
   if(!extent.count)return -1;
  }
  unsigned offset=at%h->block;size_t take=MIN((u64)n,(extent.count-relative)*h->block-offset);
  u64 physical=h->alloc+((u64)extent.start+relative)*h->block+offset;
  if(hread(h,physical,p,take))return -1;at+=take;p=(u8*)p+take;n-=take;
 }return 0;
}
static int load_hfs(Hfs*h,ForeignIo*i){
 memset(h,0,sizeof *h);h->io=i;if(!i||!i->alloc||!i->free||i->sectors>~(u64)0/512)return -1;h->bytes=i->sectors*512;u8 b[512];
 if(hread(h,1024,b,512))return -1;u16 signature=hb2(b);
 if(signature==0x4244&&(hb2(b+124)==0x482b||hb2(b+124)==0x4858)){
  u32 block=hb4(b+20);u64 base=(u64)hb2(b+28)*512+(u64)hb2(b+126)*block,bytes=(u64)hb2(b+128)*block;
  if(block<512||block%512||base>h->bytes||bytes>h->bytes-base||bytes<2048)return -1;h->base=base;h->bytes=bytes;
  if(hread(h,1024,b,512))return -1;signature=hb2(b);
 }
 if(signature==0x482b||signature==0x4858){
  h->plus=1;h->sensitive=signature==0x4858;
  if(hb2(b+2)!=(h->sensitive?5:4))return -1;
  u8 original[512];memcpy(original,b,sizeof b);if(hj_open(h,b)||hread(h,1024,b,sizeof b)||memcmp(original,b,4)||memcmp(original+40,b+40,8))return -1;
  h->created=hb4(b+16);h->signature=signature;h->block=hb4(b+40);h->blocks=hb4(b+44);
  if(h->block<512||(h->block&(h->block-1))||h->block>1024*1024||!h->blocks||(u64)h->blocks*h->block>h->bytes)return -1;
  if(forkplus(h,&h->extents,b+192,3)||forkplus(h,&h->catalogue,b+272,4)||forkplus(h,&h->attributes,b+352,8))return -1;
 }else if(signature==0x4244){
  if(!(hb2(b+10)&(1u<<8))||(hb2(b+10)&(1u<<11)))return -1;
  h->block=hb4(b+20);h->blocks=hb2(b+18);h->alloc=(u64)hb2(b+28)*512;
  if(h->block<512||h->block%512||!h->blocks||h->alloc>h->bytes||(u64)h->blocks*h->block>h->bytes-h->alloc)return -1;
  if(forkclassic(h,&h->extents,b+134,hb4(b+130),3)||forkclassic(h,&h->catalogue,b+150,hb4(b+146),4))return -1;
 }else return -1;
 h->nodes=i->alloc(i->context,h->attributes.size?98304:65536);if(!h->nodes)return -1;
 if(tree_init(h,&h->ext,&h->extents,h->nodes+32768,1)||tree_init(h,&h->cat,&h->catalogue,h->nodes,0)||(h->attributes.size&&tree_init(h,&h->attr,&h->attributes,h->nodes+65536,0))){i->free(i->context,h->nodes);h->nodes=NULL;return -1;}
 /* HFS+ binary-comparison catalogue attribute (HFSX). We scan leaves but
  * preserve exact UTF8 spelling, using ASCII folding only on HFS/HFS+. */
 if(h->plus){unsigned comparison=h->cat.buffer[14+37];
  if(comparison!=0xbc&&comparison!=0xcf){i->free(i->context,h->nodes);h->nodes=NULL;return -1;}
  h->sensitive=comparison==0xbc;
 }
 return 0;
}
static void close_hfs(Hfs*h){if(h->nodes)h->io->free(h->io->context,h->nodes);hj_close(h);}
static int open_hfs(Hfs*h,ForeignIo*i){int r=load_hfs(h,i);if(r)close_hfs(h);return r;}
static int utf8_h(char*out,unsigned*used,u32 c){unsigned n=c<128?1:c<2048?2:c<65536?3:4;if(!c||c=='/'||c==':'||c>0x10ffff||(c>=0xd800&&c<=0xdfff)||*used+n>=1021)return -1;
 if(n==1)out[(*used)++]=c;else{out[(*used)++]=(n==2?0xc0:n==3?0xe0:0xf0)|(c>>(6*(n-1)));for(int j=n-2;j>=0;j--)out[(*used)++]=0x80|((c>>(6*j))&63);}return 0;
}
static const u16 macroman_h[128]={
 0x00c4,0x00c5,0x00c7,0x00c9,0x00d1,0x00d6,0x00dc,0x00e1,0x00e0,0x00e2,0x00e4,0x00e3,0x00e5,0x00e7,0x00e9,0x00e8,
 0x00ea,0x00eb,0x00ed,0x00ec,0x00ee,0x00ef,0x00f1,0x00f3,0x00f2,0x00f4,0x00f6,0x00f5,0x00fa,0x00f9,0x00fb,0x00fc,
 0x2020,0x00b0,0x00a2,0x00a3,0x00a7,0x2022,0x00b6,0x00df,0x00ae,0x00a9,0x2122,0x00b4,0x00a8,0x2260,0x00c6,0x00d8,
 0x221e,0x00b1,0x2264,0x2265,0x00a5,0x00b5,0x2202,0x2211,0x220f,0x03c0,0x222b,0x00aa,0x00ba,0x03a9,0x00e6,0x00f8,
 0x00bf,0x00a1,0x00ac,0x221a,0x0192,0x2248,0x2206,0x00ab,0x00bb,0x2026,0x00a0,0x00c0,0x00c3,0x00d5,0x0152,0x0153,
 0x2013,0x2014,0x201c,0x201d,0x2018,0x2019,0x00f7,0x25ca,0x00ff,0x0178,0x2044,0x20ac,0x2039,0x203a,0xfb01,0xfb02,
 0x2021,0x00b7,0x201a,0x201e,0x2030,0x00c2,0x00ca,0x00c1,0x00cb,0x00c8,0x00cd,0x00ce,0x00cf,0x00cc,0x00d3,0x00d4,
 0xf8ff,0x00d2,0x00da,0x00db,0x00d9,0x0131,0x02c6,0x02dc,0x00af,0x02d8,0x02d9,0x02da,0x00b8,0x02dd,0x02db,0x02c7};
typedef struct {
 u32 id;const char*name;u64 off,size,block,first;void*out;size_t bytes;int found,extension,inline_data;
 HFork fork;HExtent extents[8];
} HAttr;
static int attribute_h(Hfs*h,const u8*p,unsigned n,void*arg){
 HAttr*q=arg;if(n<14)return -1;unsigned key=hb2(p)+2,chars=hb2(p+12);if(key>n||key<14||(key&1)||chars>(key-14)/2)return -1;
 if(hb4(p+4)!=q->id||chars!=strlen(q->name))return 0;
 for(unsigned j=0;j<chars;j++)if(hb2(p+14+j*2)!=(u8)q->name[j])return 0;
 u64 start=hb4(p+8);p+=key;n-=key;if(n<4)return -1;u32 type=hb4(p);
 if(q->extension){
  if(type!=0x30||start>q->block)return 0;if(n<72)return -1;HExtent e[8];for(unsigned j=0;j<8;j++)e[j]=(HExtent){hb4(p+8+j*8),hb4(p+12+j*8)};
  u64 blocks;if(extents_valid(h,e,8,&blocks)||start+blocks>h->blocks)return -1;
  if(q->block-start>=blocks)return 0;if(q->found++)return -1;q->first=start;memcpy(q->extents,e,sizeof e);return 0;
 }
 if(start)return 0;if(q->found++)return -1;
 if(type==0x10){
  if(n<16||hb4(p+12)>n-16)return -1;q->size=hb4(p+12);q->inline_data=1;
  if(q->out&&q->off<q->size){q->bytes=MIN((u64)q->bytes,q->size-q->off);memcpy(q->out,p+16+q->off,q->bytes);}else q->bytes=0;
 }else if(type==0x20){if(n<88||forkplus(h,&q->fork,p+8,q->id))return -1;q->size=q->fork.size;}
 else return -1;return 0;
}
static i64 attribute_read_h(Hfs*h,u32 id,const char*name,u64 off,void*out,size_t n,u64*size){
 if(!h->attr.nodes)return -1;HAttr q={.id=id,.name=name,.off=off,.out=out,.bytes=n};
 if(scan_h(h,&h->attr,0,attribute_h,&q)||!q.found)return -1;if(size)*size=q.size;if(!out)return 0;if(off>=q.size)return 0;
 n=MIN((u64)n,q.size-off);if(q.inline_data)return q.bytes;size_t done=0;
 while(done<n){
  u64 at=off+done,block=at/h->block,relative=block;HExtent extent={0};
  for(unsigned j=0;j<8;j++){if(relative<q.fork.e[j].count){extent=q.fork.e[j];break;}relative-=q.fork.e[j].count;}
  if(!extent.count){HAttr x={.id=id,.name=name,.block=block,.extension=1};if(scan_h(h,&h->attr,0,attribute_h,&x)||!x.found)return -1;
   relative=block-x.first;for(unsigned j=0;j<8;j++){if(relative<x.extents[j].count){extent=x.extents[j];break;}relative-=x.extents[j].count;}if(!extent.count)return -1;
  }
  unsigned inside=at%h->block;size_t take=MIN((u64)(n-done),(extent.count-relative)*h->block-inside);
  if(hread(h,((u64)extent.start+relative)*h->block+inside,(u8*)out+done,take))return -1;done+=take;
 }return done;
}
typedef struct {Hfs*h;HFile*f;} HCompressed;
static i64 compressed_attr_h(void*x,u64 at,void*out,size_t n,u64*size){HCompressed*c=x;return attribute_read_h(c->h,c->f->id,"com.apple.decmpfs",at,out,n,size);}
static i64 compressed_resource_h(void*x,u64 at,void*out,size_t n,u64*size){
 HCompressed*c=x;HFork*f=&c->f->resource;if(size)*size=f->size;if(!out)return 0;if(at>=f->size)return 0;n=MIN((u64)n,f->size-at);return forkread(c->h,f,at,out,n,0)?-1:(i64)n;
}
static AppleCompressed compression_h(HCompressed*c){return (AppleCompressed){c,compressed_attr_h,compressed_resource_h};}
static int catalogue_record(Hfs*h,const u8*p,unsigned n,u32*parent,HFile*f){
 unsigned key=h->plus?(n>=2?hb2(p)+2:0):(n?p[0]+1:0);key=(key+1)&~1u;if(!key||key>n)return -1;
 memset(f,0,sizeof *f);unsigned used=0;
 if(h->plus){if(key<8)return -1;*parent=hb4(p+2);unsigned chars=hb2(p+6);if(chars>255||8+chars*2>key)return -1;
  unsigned first=0;static const char private_name[]="HFS+ Private Data";
  if(chars==4+sizeof private_name-1&&!hb8(p+8)){
   int match=1;for(unsigned j=0;j<sizeof private_name-1;j++)if(hb2(p+16+j*2)!=(u8)private_name[j])match=0;
   if(match){f->private_data=1;first=4;}
  }
  static const char directory_private[]=".HFS+ Private Directory Data\r";
  if(chars==sizeof directory_private-1){int match=1;for(unsigned j=0;j<chars;j++)if(hb2(p+8+j*2)!=(u8)directory_private[j])match=0;if(match)f->private_data=2;}
  for(unsigned j=first;j<chars;j++){u32 c=hb2(p+8+j*2);if(c>=0xd800&&c<=0xdbff){if(++j>=chars)return -1;u32 d=hb2(p+8+j*2);if(d<0xdc00||d>0xdfff)return -1;c=0x10000+((c-0xd800)<<10)+(d-0xdc00);}if(utf8_h(f->name,&used,c))return -1;}
 }else{if(key<8)return -1;*parent=hb4(p+2);unsigned chars=p[6];if(chars>31||7+chars>key)return -1;
  for(unsigned j=0;j<chars;j++){unsigned c=p[7+j];if(utf8_h(f->name,&used,c<128?c:macroman_h[c-128]))return -1;}
 }
 f->name[used]=0;p+=key;n-=key;unsigned type=h->plus?(n>=2?hb2(p):0):(n?p[0]:0);
 if(type==3||type==4)return 1; /* reverse/thread record, not a child */
 if(!used)return -1;
 if(h->plus&&n>=16)f->created=hb4(p+12);
 if(type==1){if(n<(h->plus?88:70))return -1;f->dir=1;f->id=h->plus?hb4(p+8):hb4(p+6);}
 else if(type==2){
  if(n<(h->plus?248:102))return -1;f->id=h->plus?hb4(p+8):hb4(p+20);
  if(h->plus){if(forkplus(h,&f->data,p+88,f->id)||forkplus(h,&f->resource,p+168,f->id))return -1;f->resource.type=255;unsigned mode=hb2(p+42)&0170000;
   f->alias=!!(hb2(p+56)&0x8000);f->symlink=mode==0120000;f->hardlink=!memcmp(p+48,"hlnkhfs+",8)?1:!memcmp(p+48,"fdrpMACS",8)?2:0;f->reference=hb4(p+44);
   f->compressed=!!(p[41]&0x20);
   f->special=(mode&&mode!=0100000&&!f->symlink);
  }else{if(forkclassic(h,&f->data,p+74,hb4(p+26),f->id)||forkclassic(h,&f->resource,p+86,hb4(p+36),f->id))return -1;f->resource.type=255;}
  f->size=f->data.size;
  if(f->compressed){HCompressed context={h,f};AppleCompressed c=compression_h(&context);u32 type;if(apple_compressed_info(&c,&type,&f->size))return -1;}
 }else return -1;
 return f->id<2?-1:0;
}
static int same_h(Hfs*h,const char*a,const char*b){return apple_name_equal(h->io,a,b,h->sensitive?APPLE_NAME_HFS_NORMAL:APPLE_NAME_HFS_FOLD);}
typedef struct {u32 parent;const char*name;HFile*file;ForeignEntry*out;int cap,skip,count,found;} HQuery;
static int visit_h(Hfs*h,const u8*p,unsigned n,void*arg){
 HQuery*q=arg;HFile f;u32 parent;int r=catalogue_record(h,p,n,&parent,&f);if(r<0)return -1;if(r||parent!=q->parent||f.private_data)return 0;
 if(q->name){int same=same_h(h,q->name,f.name);if(same<0)return -1;if(!same)return 0;if(q->found)return -1;*q->file=f;q->found=1;return 0;}
 if(q->skip){q->skip--;return 0;}if(q->count>=q->cap)return 1;
 ForeignEntry*e=q->out+q->count++;*e=(ForeignEntry){.dir=f.dir,.size=f.size,.ro=1};strset(e->name,f.name,sizeof e->name);return q->count==q->cap?1:0;
}
static int root_catalogue_h(Hfs*h,const u8*p,unsigned n,void*arg){
 int*found=arg;u32 parent;HFile f;int status=catalogue_record(h,p,n,&parent,&f);if(status<0)return -1;
 if(!status&&f.id==2){if(!f.dir||parent!=1)return -1;*found=1;return 1;}return 0;
}
typedef struct {HFile file;int found,kind;} PrivateH;
static int private_h(Hfs*h,const u8*p,unsigned n,void*arg){
 PrivateH*q=arg;HFile f;u32 parent;int r=catalogue_record(h,p,n,&parent,&f);if(r<0)return -1;
 if(!r&&parent==2&&f.private_data==q->kind&&f.dir){if(q->found)return -1;q->file=f;q->found=1;}return 0;
}
static int follow_hard_h(Hfs*h,HFile*f){
 if(!f->hardlink)return 0;int directory=f->hardlink==2;PrivateH q={.kind=f->hardlink};if(!f->reference||scan_h(h,&h->cat,0,private_h,&q)||!q.found||q.file.created!=f->created)return -1;
 char name[32],num[24],visible[1021];strset(visible,f->name,sizeof visible);strset(name,directory?"dir_":"iNode",sizeof name);number(num,f->reference);append(name,num,sizeof name);
 HQuery lookup={.parent=q.file.id,.name=name,.file=f};if(scan_h(h,&h->cat,0,visit_h,&lookup)||!lookup.found||f->dir!=directory||f->hardlink)return -1;
 strset(f->name,visible,sizeof f->name);return 0;
}
#include "hfs_alias_ro.h"
static int resolve_h(Hfs*h,const char*path,HFile*f){
 if(!path||*path!='/')return -1;int root=0;if(scan_h(h,&h->cat,0,root_catalogue_h,&root)<0||!root)return -1;
 char*owned=NULL;unsigned links=0;int result=-1;
restart:
 *f=(HFile){.dir=1,.id=2};const char*base=path;
 while(*path){while(*path=='/')path++;if(!*path)break;
  if(!f->dir&&eq(path,"..namedfork/rsrc")){f->data=f->resource;f->size=f->resource.size;f->special=f->compressed=0;result=0;goto done;}
  if(!f->dir)goto done;const char*component=path;char name[1021];unsigned n=0;
  while(*path&&*path!='/'){if(n>=sizeof name-1)goto done;name[n++]=*path++;}name[n]=0;if(eq(name,".")||eq(name,".."))goto done;
  HQuery q={.parent=f->id,.name=name,.file=f};if(scan_h(h,&h->cat,0,visit_h,&q)||!q.found||follow_hard_h(h,f)||ha_follow(h,f,&links))goto done;
  if(f->symlink){
   /* Like POSIX ELOOP: this bounds malformed link expansion, not ordinary
    * directory depth, which is no longer capped at 64 components. */
   if(++links>40||f->special||!f->size||f->size>~(size_t)0-1)goto done;
   char*target=h->io->alloc(h->io->context,f->size+1);if(!target)goto done;
   if(forkread(h,&f->data,0,target,f->size,0)){h->io->free(h->io->context,target);goto done;}target[f->size]=0;
   char*next=foreign_link_path(h->io,base,component-base,target,f->size,path);h->io->free(h->io->context,target);if(!next)goto done;
   if(owned)h->io->free(h->io->context,owned);owned=next;path=owned;goto restart;
  }
 }result=0;
done:if(owned)h->io->free(h->io->context,owned);return result;
}
int hfs_volume_stat(ForeignIo*i,const char*path,ForeignEntry*out){
 if(!out)return -1;Hfs h;if(open_hfs(&h,i))return -1;HFile f;int r=resolve_h(&h,path,&f);
 if(!r){*out=(ForeignEntry){.size=f.size,.dir=f.dir,.ro=1};strset(out->name,f.name,sizeof out->name);}close_hfs(&h);return r;
}
int hfs_volume_list(ForeignIo*i,const char*path,ForeignEntry*out,int cap,int skip){
 if(cap<0||skip<0||(!out&&cap))return -1;Hfs h;if(open_hfs(&h,i))return -1;HFile f;int r=-1;
 if(!resolve_h(&h,path,&f)&&f.dir){HQuery q={.parent=f.id,.out=out,.cap=cap,.skip=skip};int status=cap?scan_h(&h,&h.cat,0,visit_h,&q):0;r=status<0?-1:q.count;
  /* Resolve hardlink sizes after the leaf walk releases its catalogue
   * buffer; a nested catalogue lookup inside visit_h would overwrite it. */
  for(int j=0;j<r;j++){HFile child;HQuery lookup={.parent=f.id,.name=out[j].name,.file=&child};if(scan_h(&h,&h.cat,0,visit_h,&lookup)||!lookup.found){r=-1;break;}
   if(child.hardlink){if(follow_hard_h(&h,&child)){r=-1;break;}out[j].size=child.size;out[j].dir=child.dir;}
  }
 }close_hfs(&h);return r;
}
i64 hfs_volume_read(ForeignIo*i,const char*path,u64 off,void*p,size_t n){
 if(n&&!p)return -1;Hfs h;if(open_hfs(&h,i))return -1;HFile f;i64 r=-1;
 if(!resolve_h(&h,path,&f)&&!f.dir&&!f.special){if(off>=f.size)r=0;else if(f.compressed){HCompressed context={&h,&f};AppleCompressed c=compression_h(&context);r=apple_compressed_read(&c,off,p,n);}else{n=MIN((u64)n,f.size-off);r=forkread(&h,&f.data,off,p,n,0)?-1:(i64)n;}}close_hfs(&h);return r;
}
