/* SPDX-License-Identifier: MIT
 * Defensive FAT32/exFAT/NTFS reader, deliberately without writes.
 * NTFS sparse/LZNT1 and attribute-list DATA extents use mount-owned scratch.
 * Encryption remains excluded; malformed metadata never fabricates success.
 */
#include "foreignfs.h"
static u16 set_sum(u16 sum,const u8*b,int primary){for(unsigned i=0;i<32;i++)if(!primary||(i!=2&&i!=3))sum=(u16)((sum>>1)|(sum<<15))+b[i];return sum;}
static u16 le16(const u8*p){return p[0]|(u16)p[1]<<8;}
static u32 le32(const u8*p){return le16(p)|(u32)le16(p+2)<<16;}
static u64 le64(const u8*p){return le32(p)|(u64)le32(p+4)<<32;}
static int power(u32 n){return n&&!(n&(n-1));}
static int rd(ForeignFs*f,u64 at,void*p,size_t n){return !f||!f->read||at>f->bytes||n>f->bytes-at?-1:f->read(f->context,at,p,n);}
static int utf8(const u16*s,unsigned n,char out[FV_NAME_BYTES]){
 unsigned used=0;for(unsigned i=0;i<n&&s[i]&&s[i]!=0xffff;i++){
  u32 c=s[i];if(c>=0xd800&&c<=0xdbff){if(++i>=n||s[i]<0xdc00||s[i]>0xdfff)return -1;c=0x10000+((c-0xd800)<<10)+(s[i]-0xdc00);}else if(c>=0xdc00&&c<=0xdfff)return -1;
  unsigned len=c<128?1:c<2048?2:c<65536?3:4;if(c=='/'||c<32||used+len>=FV_NAME_BYTES)return -1;
  if(len==1)out[used++]=c;else{out[used++]=(len==2?0xc0:len==3?0xe0:0xf0)|(c>>(6*(len-1)));for(unsigned j=len-1;j;j--)out[used++]=0x80|((c>>(6*(j-1)))&63);}
 }out[used]=0;return used?0:-1;
}
/* Legacy aliases only for invalid/non-path names. Every valid 255-unit
 * on-disk component now fits losslessly in the private reader namespace.
 * The global Dirent/PATHLEN migration remains a separate ABI concern. */
static void alias(char out[FV_NAME_BYTES],u64 id){strset(out,"Nome-lungo-",FV_NAME_BYTES);char num[24];number(num,id);append(out,num,FV_NAME_BYTES);}
static int cluster_ok(ForeignFs*f,u32 c){return c>=2&&(u64)c<f->clusters+2ull;}
void fv_immutable_cache(ForeignFs*f){if(f){f->immutable_cache=1;f->fat_cached[0]=f->fat_cached[1]=0;f->chain_valid=0;}}
static int fat_bytes(ForeignFs*f,u64 at,void*out,unsigned n){
 if(!f->immutable_cache)return rd(f,at,out,n);
 if(at>f->bytes||n>f->bytes-at)return -1;u8*p=out;
 while(n){
  unsigned slot=2;
  for(unsigned j=0;j<2;j++)if(f->fat_cached[j]&&at>=f->fat_cached_at[j]&&at-f->fat_cached_at[j]<f->fat_cached[j]){slot=j;break;}
  if(slot==2){
   slot=f->fat_mru^1u;u64 base=at&~(u64)(sizeof f->fat_page[0]-1);unsigned take=MIN((u64)sizeof f->fat_page[0],f->bytes-base);f->fat_cached[slot]=0;
   if(rd(f,base,f->fat_page[slot],take))return -1;f->fat_cached_at[slot]=base;f->fat_cached[slot]=take;
  }
  f->fat_mru=slot;unsigned offset=at-f->fat_cached_at[slot],take=MIN(n,f->fat_cached[slot]-offset);memcpy(p,f->fat_page[slot]+offset,take);p+=take;at+=take;n-=take;
 }return 0;
}
static int next_cluster(ForeignFs*f,u32 c,u32*out){
 u8 b[4];if(!cluster_ok(f,c))return -1;u32 n,end;
 if(f->type==FS_FAT12){if(fat_bytes(f,f->fat+c+c/2,b,2))return -1;n=le16(b);n=c&1?n>>4:n&4095;end=0xff8;}
 else if(f->type==FS_FAT16){if(fat_bytes(f,f->fat+(u64)c*2,b,2))return -1;n=le16(b);end=0xfff8;}
 else{if(fat_bytes(f,f->fat+(u64)c*4,b,4))return -1;n=le32(b);if(f->type==FS_FAT32)n&=0xfffffff;end=f->type==FS_FAT32?0xffffff8u:0xfffffff8u;}
 if(n>=end){*out=0;return 0;}if(!cluster_ok(f,n)||n==c)return -1;*out=n;return 0;
}
static int chain_at(ForeignFs*f,u32 start,u64 hops,u32*out){
 u32 c=start,slow=start,fast=start;int detect=1;
 while(hops--){if(next_cluster(f,c,&c))return -1;if(!c){*out=0;return 0;}
  if(detect){if(next_cluster(f,slow,&slow))return -1;for(int i=0;i<2&&fast;i++)if(next_cluster(f,fast,&fast))return -1;
   if(!fast||!slow)detect=0;else if(fast==slow)return -1;
  }
 }*out=c;return 0;
}
static int cluster_at(ForeignFs*f,const FvNode*n,u64 index,u32*out){
 if(index>=f->clusters||!cluster_ok(f,n->start))return -1;u32 c=n->start;
 if(f->type==FS_EXFAT&&(n->flags&2)){if(index>f->clusters+1ull-c)return -1;c+=index;}
 else if(f->immutable_cache){
  if(!f->chain_valid||f->chain_id!=n->id||f->chain_size!=n->size||f->chain_start!=n->start||f->chain_flags!=n->flags||index<f->chain_index){
   f->chain_id=n->id;f->chain_size=n->size;f->chain_start=n->start;f->chain_flags=n->flags;f->chain_index=0;
   f->chain_cluster=f->chain_slow=f->chain_fast=n->start;f->chain_detect=f->chain_valid=1;
  }
  while(f->chain_index<index){
   if(next_cluster(f,f->chain_cluster,&f->chain_cluster)||!f->chain_cluster)goto bad_chain;
   if(f->chain_detect){
    if(next_cluster(f,f->chain_slow,&f->chain_slow))goto bad_chain;
    for(unsigned j=0;j<2&&f->chain_fast;j++)if(next_cluster(f,f->chain_fast,&f->chain_fast))goto bad_chain;
    if(!f->chain_slow||!f->chain_fast)f->chain_detect=0;else if(f->chain_slow==f->chain_fast)goto bad_chain;
   }f->chain_index++;
  }c=f->chain_cluster;
 }else if(chain_at(f,c,index,&c)||!c)return -1;
 *out=c;return 0;
bad_chain:f->chain_valid=0;return -1;
}
static i64 cluster_read(ForeignFs*f,const FvNode*n,u64 off,void*p,size_t bytes,int directory){
 if(!directory){if(off>=n->size)return 0;bytes=MIN(bytes,n->size-off);}size_t done=0;
 while(done<bytes){u64 at=off+done;u32 c;if(cluster_at(f,n,at/f->cluster,&c))return -1;
  size_t k=MIN(bytes-done,f->cluster-at%f->cluster);
  if(f->type==FS_EXFAT&&at>=n->valid&&!directory)memset((u8*)p+done,0,k);
  else{
   size_t limit=MIN(bytes-done,(size_t)65536);
   if(f->type==FS_EXFAT&&!directory){k=MIN(k,n->valid-at);limit=MIN((u64)limit,n->valid-at);}
   /* Only frozen image sources may gather a physical extent. Validate every
    * FAT link (including the retained cycle detector) before combining I/O;
    * adjacency is never inferred from the file size or first cluster alone.
    * Bound each transfer to the existing ImageSource 64 KiB I/O quantum.
    * Mutable mounts retain their original metadata-observation behaviour. */
   if(f->immutable_cache){
    k=MIN(k,limit);u64 index=at/f->cluster;u32 last=c;
    while(k<limit&&(at+k)%f->cluster==0){
     u32 next;if(cluster_at(f,n,++index,&next))return -1;
     if(next!=last+1)break;
     size_t take=MIN(limit-k,(size_t)f->cluster);k+=take;last=next;
    }
   }
   if(rd(f,f->heap+(u64)(c-2)*f->cluster+at%f->cluster,(u8*)p+done,k))return -1;
  }
  done+=k;
 }return done;
}
static int dir_entry(ForeignFs*f,const FvNode*d,u64 index,u8 b[32]){
 if(f->root_entries&&(d->flags&0x80000000u)){if(index>=f->root_entries)return 0;return rd(f,f->fixed_root+index*32,b,32)?-1:1;}
 if(index>=(u64)f->clusters*f->cluster/32)return -1;
 if(d->size&&index>=d->size/32)return 0;
 u64 offset=index*32;u32 c=d->start;u64 hops=offset/f->cluster;
 if(!cluster_ok(f,c))return -1;
 if(f->type==FS_EXFAT&&(d->flags&2)){if(hops>f->clusters+1ull-c)return -1;c+=hops;}
 else{if(chain_at(f,c,hops,&c))return -1;if(!c)return 0;}
 return rd(f,f->heap+(u64)(c-2)*f->cluster+offset%f->cluster,b,32)?-1:1;
}
/* Consume mapping pairs directly. The encoded record bounds the input;
 * no expanded-run count or provisional 1 Ti-cluster ceiling is imposed. */
static int runs(ForeignFs*f,const u8*p,size_t len,u64 target,FvRun*out,unsigned*used){
 u64 vcn=0;i64 lcn=0;size_t at=0;int found=0;u64 physical=f->bytes/f->cluster,maximum=~(u64)0/f->cluster;
 while(at<len&&p[at]){unsigned a=p[at]&15,b=p[at]>>4;at++;if(!a||a>8||b>8||a+b>len-at)return -1;
  u64 length=0,delta=0;for(unsigned i=0;i<a;i++)length|=(u64)p[at+i]<<(8*i);at+=a;
  for(unsigned i=0;i<b;i++)delta|=(u64)p[at+i]<<(8*i);if(b&&b<8&&(p[at+b-1]&128))delta|=~0ull<<(8*b);at+=b;
  if(!length||length>maximum||vcn>maximum-length)return -1;
  i64 change=(i64)delta;if(b&&((change>0&&lcn>INT64_MAX-change)||(change<0&&change< -lcn)))return -1;if(b)lcn+=change;
  if(b&&((u64)lcn>=physical||length>physical-(u64)lcn))return -1;
  if(out&&target>=vcn&&target-vcn<length){*out=(FvRun){vcn,(u64)lcn,length,!b};found=1;}
  vcn+=length;
 }if(at>=len||!vcn||(out&&!found))return -1;if(used)*used=at+1;return 0;
}
static int run_read(ForeignFs*f,const u8*r,unsigned nr,u64 off,void*p,size_t len){
 while(len){u64 v=off/f->cluster;FvRun run;if(runs(f,r,nr,v,&run,NULL))return -1;
  size_t n=MIN((u64)len,(run.length-(v-run.vcn))*f->cluster-off%f->cluster);
  if(run.sparse)memset(p,0,n);else if(rd(f,(run.lcn+v-run.vcn)*f->cluster+off%f->cluster,p,n))return -1;
  p=(u8*)p+n;off+=n;len-=n;
 }return 0;
}
static int nt_mft_read(ForeignFs*,u64,void*,size_t);
static int record(ForeignFs*f,u64 id,u8*b,int first){
 if(!f->record||id>=f->mft_size/f->record)return -1;
 if(first?rd(f,f->mft,b,f->record):(f->mft_stream?nt_mft_read(f,id*f->record,b,f->record):run_read(f,f->large_runs?f->large_runs:f->runs,f->nruns,id*f->record,b,f->record)))return -1;
 if(memcmp(b,"FILE",4))return -1;u16 at=le16(b+4),n=le16(b+6);
 if(n!=f->record/f->bps+1||at<8||(u32)at+n*2>f->record)return -1;
 for(unsigned i=1;i<n;i++){u8*p=b+i*f->bps-2;if(le16(p)!=le16(b+at))return -1;memcpy(p,b+at+i*2,2);}
 if(le32(b+24)>f->record||le32(b+24)<le16(b+20)||le16(b+20)<24)return -1;return 0;
}
static const u8*attr_next(const u8*b,u32*at,u32 limit){
 if(*at>limit||limit-*at<8)return 0;const u8*a=b+*at;if(le32(a)==0xffffffff)return 0;u32 size=le32(a+4);
 if(size<24||size>limit-*at||size&7){*at=0xffffffff;return 0;}*at+=size;return a;
}
static int data_attr(ForeignFs*f,const u8*b,u64*size,const u8**data,const u8**mapping,unsigned*nr,u64*valid){
 u32 at=le16(b+20),limit=le32(b+24);const u8*a;int found=0;
 while((a=attr_next(b,&at,limit))){u32 type=le32(a),len=le32(a+4);if(type==0x20)return -1;
  if(type!=0x80||a[9])continue;if(found++||le16(a+12)&0x4001)return -1;
  if(a[8]){if(len<64||le64(a+16)||le16(a+32)<64||le16(a+32)>=len||runs(f,a+le16(a+32),len-le16(a+32),0,NULL,nr))return -1;*size=le64(a+48);*valid=le64(a+56);if(*valid>*size)return -1;*data=0;*mapping=a+le16(a+32);}
  else{u32 n=le32(a+16),off=le16(a+20);if(off<24||off>len||n>len-off)return -1;*size=*valid=n;*data=a+off;*nr=0;}
 }return at==0xffffffff||!found?-1:0;
}
/* Per-read NTFS stream metadata. No singleton libntfs state is re-entered by
 * a nested image source. All extents are copied before the next FILE load. */
typedef struct NtExtent {struct NtExtent*next;u64 low,high;unsigned nr;u8 map[];} NtExtent;
typedef struct {NtExtent*head;u64 size,valid;u16 flags,unit;u8*resident;} NtStream;
static void nt_close(ForeignFs*f,NtStream*s){while(s->head){NtExtent*n=s->head->next;f->free(f->context,s->head);s->head=n;}if(s->resident){f->free(f->context,s->resident);s->resident=NULL;}}
static int nt_add(ForeignFs*f,NtStream*s,const u8*a){
 u32 len=le32(a+4);if(!a[8]||len<64||le16(a+12)&0x4000)return -1;
 u64 low=le64(a+16),high=le64(a+24);unsigned off=le16(a+32),nr;
 if(high<low||high==~(u64)0||off<64||off>=len||runs(f,a+off,len-off,0,NULL,&nr))return -1;
 FvRun last;if(runs(f,a+off,nr,high-low,&last,NULL)||last.vcn+last.length!=high-low+1)return -1;
 if(low&&(le16(a+12)!=s->flags||le16(a+34)!=s->unit))return -1;
 if(!low){s->size=le64(a+48);s->valid=le64(a+56);s->flags=le16(a+12);s->unit=le16(a+34);if(s->valid>s->size)return -1;}
 NtExtent*e=f->alloc(f->context,sizeof *e+nr);if(!e)return -1;
 *e=(NtExtent){.low=low,.high=high,.nr=nr};memcpy(e->map,a+off,nr);
 NtExtent**link=&s->head;NtExtent*previous=NULL;while(*link&&(*link)->low<low){previous=*link;link=&(*link)->next;}
 if((previous&&previous->high>=low)||(*link&&high>=(*link)->low)){f->free(f->context,e);return -1;}e->next=*link;*link=e;return 0;
}
static int nt_map(ForeignFs*f,NtStream*s,u64 vcn,FvRun*r){
 for(NtExtent*e=s->head;e;e=e->next)if(vcn>=e->low&&vcn<=e->high){if(runs(f,e->map,e->nr,vcn-e->low,r,NULL))return -1;r->vcn+=e->low;return 0;}return -1;
}
/* Only reachable, initialized MFT extents may bootstrap extension FILEs.
 * No recursion into a not-yet-mapped MFT run and no sparse MFT metadata. */
static int nt_mft_read(ForeignFs*f,u64 off,void*out,size_t n){
 NtStream*s=f->mft_stream;if(!s||off>s->valid||n>s->valid-off)return -1;
 while(n){FvRun r;u64 v=off/f->cluster;if(nt_map(f,s,v,&r)||r.sparse)return -1;
  size_t take=MIN((u64)n,(r.length-(v-r.vcn))*f->cluster-off%f->cluster);
  if(!take||rd(f,(r.lcn+v-r.vcn)*f->cluster+off%f->cluster,out,take))return -1;
  n-=take;off+=take;out=(u8*)out+take;
 }return 0;
}
/* A listed DATA stream may be resident in the base or extension FILE.
 * Copy its payload before the next FILE load overwrites the shared scratch. */
static int nt_data_add(ForeignFs*f,NtStream*s,const u8*a){
 if(s->resident)return -1;
 if(a[8])return nt_add(f,s,a);
 u32 len=le32(a+4),n=le32(a+16);unsigned off=le16(a+20);
 if(s->head||le16(a+12)||off<24||off>len||n>len-off)return -1;
 s->resident=f->alloc(f->context,n?n:1);if(!s->resident)return -1;
 memcpy(s->resident,a+off,n);s->size=s->valid=n;return 0;
}
/* LZNT1, independently implemented from its 4KiB sub-block format. Token
 * split changes at powers of two of the current sub-block output position. */
static int nt_lznt1(const u8*src,size_t n,u8*out,size_t cap,size_t*produced){
 size_t in=0,done=0;while(in<n){
  if(n-in<2)return -1;u16 h=le16(src+in);in+=2;
  if(!h){while(in<n)if(src[in++])return -1;break;}
  size_t bytes=(h&4095)+1,end=in+bytes,start=done;
  if((h&0x7000)!=0x3000||bytes>n-in)return -1;
  if(!(h&0x8000)){if(bytes>4096||bytes>cap-done)return -1;memcpy(out+done,src+in,bytes);done+=bytes;in=end;}
  else while(in<end){u8 flags=src[in++];for(unsigned bit=0;bit<8&&in<end;bit++){
   if(flags&(1u<<bit)){
    if(end-in<2||done==start)return -1;u16 t=le16(src+in);in+=2;unsigned shift=12,mask=4095;
    for(size_t pos=done-start-1;pos>=16;pos>>=1){shift--;mask>>=1;}
    size_t distance=(t>>shift)+1,length=(t&mask)+3;
    if(distance>done-start||length>4096-(done-start)||length>cap-done)return -1;
    while(length--){out[done]=out[done-distance];done++;}
   }else{if(done-start==4096||done==cap)return -1;out[done++]=src[in++];}
  }}
  if(in!=end||done==start||done-start>4096)return -1;
  /* Only the final sub-block may be shorter than 4KiB. */
  if(done-start<4096&&in<n&&!(n-in>=2&&!le16(src+in)))return -1;
 }*produced=done;return 0;
}
/* Match the full UTF-16 attribute name, never merely its instance number.
 * Name/value or name/mapping overlap is malformed, not an unnamed fallback. */
static int nt_name_match(const u8*name,unsigned units,const FvNode*selection){
 if(!units)return !selection||!selection->stream[0];
 u16 text[255];char encoded[FV_NAME_BYTES];if(units>255)return -1;
 for(unsigned j=0;j<units;j++){text[j]=le16(name+j*2);if(!text[j]||text[j]==0xffff)return -1;}
 if(utf8(text,units,encoded))return -1;
 return selection&&selection->stream[0]&&eq(encoded,selection->stream);
}
static int nt_attr_match(const u8*a,const FvNode*selection){
 unsigned units=a[9],off=le16(a+10);u32 len=le32(a+4);
 if(!units)return nt_name_match(NULL,0,selection);
 unsigned head=a[8]?64:24;if(len<head||off<head||off>len||units*2>len-off)return -1;
 unsigned payload=le16(a+(a[8]?32:20));if(payload<off+units*2)return -1;
 return nt_name_match(a+off,units,selection);
}
static int nt_validate_utf16(const u8*name,unsigned units){
 if(units>255)return -1;u16 text[255];char encoded[FV_NAME_BYTES];
 for(unsigned i=0;i<units;i++){text[i]=le16(name+2*i);if(!text[i]||text[i]==0xffff)return -1;}
 return units?utf8(text,units,encoded):0;
}
/* Attribute-list names and FILE attribute names are UTF-16 and must agree
 * exactly; an instance match alone is never enough. */
static int nt_list_attr_name(const u8*entry,const u8*a){
 unsigned en=entry[6],eo=entry[7],an=a[9],ao=le16(a+10),alen=le32(a+4),head=a[8]?64:24;
 if(en&&(eo<26||eo>le16(entry+4)||en*2>le16(entry+4)-eo||nt_validate_utf16(entry+eo,en)))return -1;
 if(alen<head||(an&&(ao<head||ao>alen||an*2>alen-ao)))return -1;
 unsigned payload=le16(a+(a[8]?32:20));if(an&&payload<ao+an*2)return -1;
 if(an&&nt_validate_utf16(a+ao,an))return -1;
 if(en!=an)return 0;return !en||!memcmp(entry+eo,a+ao,en*2);
}
static NtExtent*nt_extent_low(NtStream*s,u64 low){for(NtExtent*e=s->head;e;e=e->next)if(e->low==low)return e;return NULL;}
/* Number of bytes in the fully contiguous prefix of a stream's mapping pairs. */
static u64 nt_extent_prefix(ForeignFs*f,NtStream*s){
 u64 next=0;for(NtExtent*e=s->head;e;e=e->next){if(e->low!=next)return next*f->cluster;if(e->high==~(u64)0)return ~0ull;next=e->high+1;}
 return next>~0ull/f->cluster?~0ull:next*f->cluster;
}
static int nt_stream_copy(ForeignFs*f,NtStream*s,u64 off,u8*out,u64 bytes){
 while(bytes){u64 v=off/f->cluster;FvRun r;if(nt_map(f,s,v,&r)||r.sparse)return -1;
  u64 avail=(r.length-(v-r.vcn))*f->cluster-off%f->cluster;size_t take=MIN(bytes,avail);
  if(!take||rd(f,(r.lcn+v-r.vcn)*f->cluster+off%f->cluster,out,take))return -1;
  off+=take;out+=take;bytes-=take;
 }return 0;
}
static int nt_open(ForeignFs*f,u64 id,u8*b,NtStream*s,int bootstrap,const FvNode*selection){
 u32 at=le16(b+20),limit=le32(b+24);const u8*a,*list=NULL;unsigned listlen=0;
 while((a=attr_next(b,&at,limit)))if(le32(a)==0x20){if(list)return -1;list=a;listlen=le32(a+4);}
 if(at==0xffffffff)return -1;
 if(!list){at=le16(b+20);while((a=attr_next(b,&at,limit)))if(le32(a)==0x80){int match=nt_attr_match(a,selection);if(match<0||(match&&nt_data_add(f,s,a)))return -1;}return at==0xffffffff||(!s->head&&!s->resident)?-1:0;}
 if(!f->alloc||!f->free)return -1;
 NtStream list_stream={0};u8*entries=NULL;u64 n=0;int result=-1;u16 base_sequence=le16(b+16);u64 base_ref=id|((u64)base_sequence<<48);
 if(!list[8]){
  unsigned off=le16(list+20);n=le32(list+16);
  if(le16(list+12)||off<24||off>listlen||n>listlen-off||!n||n>f->bytes)goto out;
  entries=f->alloc(f->context,n);if(!entries)goto out;memcpy(entries,list+off,n);
 }else{
  if(listlen<64||le16(list+12)||le64(list+16)||le16(list+32)<64||le16(list+32)>=listlen)goto out;
  if(nt_add(f,&list_stream,list)||!list_stream.head||list_stream.head->low||list_stream.flags||list_stream.unit)goto out;
  n=list_stream.size;if(!n||n>f->bytes||list_stream.valid!=n)goto out;
  entries=f->alloc(f->context,n);if(!entries)goto out;
  u64 copied=0,parsed=0;int saw_base=0;
  for(;;){
   u64 available=MIN(n,nt_extent_prefix(f,&list_stream));
   if(available<copied|| (available>copied&&nt_stream_copy(f,&list_stream,copied,entries+copied,available-copied)))goto out;
   copied=available;int discovered=0;
   while(parsed<copied){
    if(copied-parsed<26)break;const u8*entry=entries+parsed;unsigned elen=le16(entry+4),names=entry[6],nameoff=entry[7];
    if(elen<26||(elen&7)||elen>copied-parsed||(names&&(nameoff<26||nameoff>elen||names*2>elen-nameoff))|| (names&&nt_validate_utf16(entry+nameoff,names)))goto out;
    u64 low=le64(entry+8),ref=le64(entry+16),rid=ref&0xffffffffffffull;u16 seq=ref>>48,instance=le16(entry+24);
    if(le32(entry)==0x20){
     /* Repeated self references are cycles/duplicate dependencies, not a
      * reason to retry the same extension indefinitely. */
     for(u64 prior=0;prior<parsed;){const u8*p=entries+prior;unsigned plen=le16(p+4);if(le32(p)==0x20&&le64(p+8)==low)goto out;prior+=plen;}
     if(rid==id){
      if(seq!=base_sequence||low||record(f,id,b,0)||le16(b+16)!=base_sequence)goto out;
      u32 ba=le16(b+20),bl=le32(b+24);const u8*base_attr;int found_base=0;
      while((base_attr=attr_next(b,&ba,bl)))if(le32(base_attr)==0x20&&le16(base_attr+14)==instance){
       int same=nt_list_attr_name(entry,base_attr);if(same!=1||!base_attr[8]||le64(base_attr+16))goto out;
       if(found_base++)goto out;
      }
      if(ba==0xffffffff||!found_base)goto out;saw_base=1;
     }
     else if(!rid||record(f,rid,b,0)||le16(b+16)!=seq||!(le16(b+22)&1)||le64(b+32)!=base_ref)goto out;
     else{
      u32 aa=le16(b+20),al=le32(b+24);const u8*x;int found=0;
      while((x=attr_next(b,&aa,al)))if(le32(x)==0x20&&le16(x+14)==instance){
       int same=nt_list_attr_name(entry,x);if(same!=1)goto out;
       if(x[8]?le64(x+16)!=low:low!=0)goto out;
       if(found++)goto out;
       if(!nt_extent_low(&list_stream,low)){if(nt_add(f,&list_stream,x))goto out;discovered=1;}
      }
      if(aa==0xffffffff||!found)goto out;
     }
    }
    parsed+=elen;
   }
   if(parsed==n){if(copied!=n||!saw_base)goto out;break;}
   if(copied==n||!discovered)goto out;
  }
 }
 {
  u64 previous=~(u64)0;unsigned data_entries=0;
  for(u64 pos=0;pos<n;){
   if(n-pos<26)goto out;const u8*entry=entries+pos;unsigned len=le16(entry+4),names=entry[6],nameoff=entry[7];
   if(len<26||(len&7)||len>n-pos||(names&&(nameoff<26||nameoff>len||names*2>len-nameoff)))goto out;pos+=len;
   if(le32(entry)!=0x80)continue;int match=nt_name_match(entry+nameoff,names,selection);if(match<0)goto out;if(!match)continue;
   u64 low=le64(entry+8),ref=le64(entry+16),rid=ref&0xffffffffffffull;
   if((data_entries++&&low<=previous)||(!s->head&&!s->resident&&low))goto out;previous=low;
   if(record(f,rid,b,0)||le16(b+16)!=(ref>>48)||!(le16(b+22)&1))goto out;
   if(rid!=id&&le64(b+32)!=base_ref)goto out;
   at=le16(b+20);limit=le32(b+24);int found=0;
   while((a=attr_next(b,&at,limit)))if(le32(a)==0x80&&le16(a+14)==le16(entry+24)){
    int same=nt_attr_match(a,selection);if(same!=1)goto out;
    if(found++||(a[8]?(le32(a+4)<64||le64(a+16)!=low):low!=0))goto out;
    if(bootstrap&&!low){NtStream check={0};if(rid||nt_add(f,&check,a))goto out;
     int identical=s->head&&!s->head->next&&check.head->high==s->head->high&&check.head->nr==s->head->nr&&check.size==s->size&&check.valid==s->valid&&check.flags==s->flags&&check.unit==s->unit&&!memcmp(check.head->map,s->head->map,s->head->nr);
     nt_close(f,&check);if(!identical)goto out;
    }else if(nt_data_add(f,s,a))goto out;
   }
   if(at==0xffffffff||!found)goto out;
  }
  result=data_entries?0:-1;
 }
out:
 if(entries)f->free(f->context,entries);nt_close(f,&list_stream);return result;
}

static i64 nt_stream_read(ForeignFs*f,const FvNode*n,u64 off,void*out,size_t bytes,u8*b){
 if(!f->alloc||!f->free)return -1;NtStream s={0};u8*encoded=NULL,*decoded=NULL;i64 result=-1;
 if(nt_open(f,n->id,b,&s,0,n)||s.size!=n->size||s.valid>s.size)goto out;
 if(s.resident){if(off>s.size||bytes>s.size-off)goto out;memcpy(out,s.resident+off,bytes);result=bytes;goto out;}
 u64 next=0;for(NtExtent*e=s.head;e;e=e->next){if(e->low!=next)goto out;next=e->high+1;}
 if(!next||s.size/f->cluster+(!!(s.size%f->cluster))>next)goto out;
 size_t initialized=off>=s.valid?0:MIN((u64)bytes,s.valid-off),done=0;
 if(s.flags&1){
  if(s.unit>16||!s.unit||(u64)f->cluster<<s.unit>65536)goto out;
  size_t unit=f->cluster<<s.unit;encoded=f->alloc(f->context,unit);decoded=f->alloc(f->context,unit);if(!encoded||!decoded)goto out;
  while(done<initialized){
   u64 at=off+done,base=at/unit*unit,first=base/f->cluster;size_t physical=0;int sparse=0;
   for(unsigned k=0;k<(1u<<s.unit);){FvRun r;if(nt_map(f,&s,first+k,&r))goto out;
    unsigned count=MIN((u64)((1u<<s.unit)-k),r.length-(first+k-r.vcn));
    if(r.sparse)sparse=1;else{if(sparse||rd(f,(r.lcn+first+k-r.vcn)*f->cluster,encoded+physical,(size_t)count*f->cluster))goto out;physical+=(size_t)count*f->cluster;}k+=count;
   }
   if(!physical)memset(decoded,0,unit);
   else if(physical==unit)memcpy(decoded,encoded,unit);
   else{size_t got=0;if(nt_lznt1(encoded,physical,decoded,unit,&got)||got<MIN((u64)unit,s.valid-base))goto out;}
   size_t take=MIN(initialized-done,unit-at%unit);memcpy((u8*)out+done,decoded+at%unit,take);done+=take;
  }
 }else{
  while(done<initialized){u64 at=off+done,vcn=at/f->cluster;FvRun r;if(nt_map(f,&s,vcn,&r))goto out;
   size_t take=MIN((u64)(initialized-done),(r.length-(vcn-r.vcn))*f->cluster-at%f->cluster);
   if(r.sparse)memset((u8*)out+done,0,take);else if(rd(f,(r.lcn+vcn-r.vcn)*f->cluster+at%f->cluster,(u8*)out+done,take))goto out;done+=take;
  }
 }
 memset((u8*)out+initialized,0,bytes-initialized);result=bytes;
out:if(encoded)f->free(f->context,encoded);if(decoded)f->free(f->context,decoded);nt_close(f,&s);return result;
}

static int nt_bootstrap(ForeignFs*f,u8*b){
 if(!f->alloc||!f->free)return -1;
 NtStream*s=f->alloc(f->context,sizeof *s);if(!s)return -1;memset(s,0,sizeof *s);f->mft_stream=s;
 u32 at=le16(b+20),limit=le32(b+24);const u8*a;int found=0;
 while((a=attr_next(b,&at,limit)))if(le32(a)==0x80&&!a[9]){
  if(found++||nt_add(f,s,a)||!s->head||s->head->low||s->flags||s->unit)return -1;
 }
 if(at==0xffffffff||!found||s->size>f->bytes||s->valid<s->size||s->size<6ull*f->record)return -1;
 f->mft_size=s->size;
 if(nt_open(f,0,b,s,1,NULL))return -1;
 u64 next=0;for(NtExtent*e=s->head;e;e=e->next){
  if(e->low!=next)return -1;
  for(u64 v=e->low;v<=e->high;){FvRun r;if(nt_map(f,s,v,&r)||r.sparse)return -1;v=r.vcn+r.length;}
  next=e->high+1;
 }
 return s->flags||s->unit||s->size/f->cluster+!!(s->size%f->cluster)>next?-1:0;
}

int fv_mount_alloc(ForeignFs*f,void*context,u64 bytes,int(*read)(void*,u64,void*,size_t),void*(*alloc)(void*,size_t),void(*free)(void*,void*)){
 if(!f||!read||bytes<512||!!alloc!=!!free)return -1;memset(f,0,sizeof *f);f->context=context;f->read=read;f->bytes=bytes;f->alloc=alloc;f->free=free;f->record_data=f->small_record;u8 b[512];if(rd(f,0,b,512))return -1;
 if(b[510]!=85||b[511]!=170)return -1;
 if(!memcmp(b+3,"NTFS    ",8)){
  f->type=FS_NTFS;f->bps=le16(b+11);if((f->bps!=512&&f->bps!=4096)||!power(b[13])||b[13]>128||!le64(b+40)||le64(b+40)>bytes/f->bps)return -1;
  f->cluster=f->bps*b[13];if(le64(b+48)>=bytes/f->cluster)return -1;f->mft=le64(b+48)*f->cluster;int v=(int8_t)b[64];f->record=v<0&&v>=-30?1u<<-v:v>0?(u32)v*f->cluster:0;
  if(!power(f->record)||f->record<f->bps||f->record>bytes||f->record/f->bps>=65535||f->mft>=bytes)return -1;
  if(f->record>sizeof f->small_record){if(!alloc||!(f->record_data=alloc(context,f->record)))return -1;}
  f->mft_size=bytes;u8*rec=f->record_data;if(record(f,0,rec,1))return -1;
  u32 at=le16(rec+20);const u8*a;int listed=0;
  while((a=attr_next(rec,&at,le32(rec+24))))if(le32(a)==0x20)listed=1;
  if(at==0xffffffff)return -1;if(listed)return nt_bootstrap(f,rec);
  const u8*data,*mapping;u64 valid;if(data_attr(f,rec,&f->mft_size,&data,&mapping,&f->nruns,&valid)||data||!f->nruns||f->mft_size>bytes)return -1;if(f->nruns>sizeof f->runs){if(!alloc||!(f->large_runs=alloc(context,f->nruns)))return -1;}
  memcpy(f->large_runs?f->large_runs:f->runs,mapping,f->nruns);f->mft_size=MIN(f->mft_size,valid);if(f->mft_size<6ull*f->record)return -1;return 0;
 }
 if(!memcmp(b+3,"EXFAT   ",8)){
  f->type=FS_EXFAT;if(b[108]<9||b[108]>12||b[109]>25-b[108]||b[110]!=1||le16(b+106)&1)return -1;
  f->bps=1u<<b[108];f->cluster=f->bps<<b[109];u64 total=le64(b+72);f->fat=(u64)le32(b+80)*f->bps;f->heap=(u64)le32(b+88)*f->bps;f->clusters=le32(b+92);f->root=le32(b+96);
  if(!total||total>bytes/f->bps||!f->clusters||!cluster_ok(f,f->root)||f->fat<24ull*f->bps||f->heap<f->fat+(u64)le32(b+84)*f->bps||(u64)(f->clusters+2ull)*4>(u64)le32(b+84)*f->bps||f->heap>total*f->bps||(u64)f->clusters*f->cluster>total*f->bps-f->heap)return -1;
  return 0;
 }
 f->bps=le16(b+11);u32 spc=b[13],nf=b[16],reserved=le16(b+14),fat=le16(b+22),total=le16(b+19),roots=le16(b+17);int fat32=!fat;
 if(!total)total=le32(b+32);if(fat32)fat=le32(b+36);
 if((f->bps!=512&&f->bps!=4096)||!power(spc)||spc>128||!reserved||!nf||nf>2||!fat||!total||total>bytes/f->bps||(fat32&&roots)||(!fat32&&!roots))return -1;
 f->cluster=f->bps*spc;f->fat=(u64)reserved*f->bps;f->fixed_root=((u64)reserved+(u64)nf*fat)*f->bps;
 f->heap=f->fixed_root+((u64)roots*32+f->bps-1)/f->bps*f->bps;
 if(f->heap>=(u64)total*f->bps)return -1;u64 clusters=((u64)total*f->bps-f->heap)/f->cluster;if(!clusters||clusters>=0xffffff5u)return -1;f->clusters=clusters;
 f->type=clusters<4085?FS_FAT12:clusters<65525?FS_FAT16:FS_FAT32;if(fat32!=(f->type==FS_FAT32))return -1;
 if(fat32){f->root=le32(b+44);u16 flags=le16(b+40);if(flags&128){unsigned active=flags&15;if(active>=nf)return -1;f->fat+=(u64)active*fat*f->bps;}if(!cluster_ok(f,f->root))return -1;}
 else f->root_entries=roots;
 u64 required=f->type==FS_FAT12?((clusters+2)*3+1)/2:(clusters+2)*(f->type==FS_FAT16?2:4);
 return required>(u64)fat*f->bps?-1:0;
}
int fv_root(ForeignFs*f,FvNode*n){
 if(!f||!n)return -1;memset(n,0,sizeof *n);n->dir=1;n->id=f->type==FS_NTFS?5:f->root;n->start=n->id;
 if(f->root_entries)n->flags=0x80000000u;strset(n->name,"/",FV_NAME_BYTES);
 if(f->type==FS_NTFS){u8*b=f->record_data;if(record(f,5,b,0)||(le16(b+22)&3)!=3)return -1;}
 else{u8 b[32];if(dir_entry(f,n,0,b)!=1)return -1;}
 return 0;
}
int fv_next(ForeignFs*f,const FvNode*d,u64*cookie,FvNode*n){
 if(!f||!d||!d->dir||!cookie||!n)return -1;
 if(f->type==FS_NTFS){
  while(*cookie<f->mft_size/f->record){u64 id=(*cookie)++;if(id<16)continue;u8*b=f->record_data;if(record(f,id,b,0))return -1;if(!(le16(b+22)&1))continue;
   u32 at=le16(b+20),limit=le32(b+24);const u8*a;int have=0;u64 size=0;char name[FV_NAME_BYTES];
   while((a=attr_next(b,&at,limit))){if(le32(a)!=0x30||a[8])continue;u32 len=le32(a+4),off=le16(a+20),vlen=le32(a+16);if(off>len||vlen>len-off||vlen<66)return -1;
    const u8*v=a+off;unsigned chars=v[64];if(v[65]==2||chars*2>vlen-66||(le64(v)&0xffffffffffffull)!=d->id)continue;u16 text[255];for(unsigned i=0;i<chars;i++)text[i]=le16(v+66+i*2);if(utf8(text,chars,name))alias(name,id);size=le64(v+48);have=1;break;
   }if(at==0xffffffff)return -1;if(!have)continue;
   if(!(le16(b+22)&2)){
    at=le16(b+20);int have_data=0;
    while((a=attr_next(b,&at,limit)))if(le32(a)==0x80&&!a[9]){
     u32 len=le32(a+4);if(a[8]){if(len<64)return -1;size=le64(a+48);}else size=le32(a+16);have_data=1;break;
    }
    if(at==0xffffffff)return -1;
    if(!have_data){
     int listed=0;at=le16(b+20);while((a=attr_next(b,&at,limit)))if(le32(a)==0x20)listed=1;
     if(at==0xffffffff)return -1;size=0;
     if(listed){if(!f->alloc||!f->free)return -1;NtStream stream={0};int error=nt_open(f,id,b,&stream,0,NULL);size=stream.size;nt_close(f,&stream);if(error)return -1;}
    }
   }
   *n=(FvNode){.id=id,.start=(u32)id,.size=size,.valid=size,.dir=!!(le16(b+22)&2)};if(id>0xffffffffu)return -1;strset(n->name,name,FV_NAME_BYTES);return 1;
  }return 0;
 }
 u16 lfn[260];memset(lfn,0,sizeof lfn);unsigned expected=0;u8 checksum=0;
 for(;;){u8 b[32];u64 id=(*cookie)++;int r=dir_entry(f,d,id,b);if(r<=0)return r;if(!b[0])return 0;
  if(f->type==FS_FAT12||f->type==FS_FAT16||f->type==FS_FAT32){
   if(b[0]==0xe5){expected=0;continue;}if(b[11]==15){unsigned ord=b[0]&31;if(b[0]&64){memset(lfn,0xff,sizeof lfn);expected=ord;checksum=b[13];}if(!ord||ord>20||ord!=expected||b[13]!=checksum||b[12]||le16(b+26)){expected=0;continue;}
    static const u8 at[13]={1,3,5,7,9,14,16,18,20,22,24,28,30};for(unsigned j=0;j<13;j++)lfn[(ord-1)*13+j]=le16(b+at[j]);expected--;continue;}
   if((b[11]&8)||b[0]=='.'){expected=0;continue;}*n=(FvNode){.id=id,.start=(f->type==FS_FAT32?(u32)le16(b+20)<<16:0)|le16(b+26),.size=le32(b+28),.valid=le32(b+28),.dir=!!(b[11]&16)};
   u8 sum=0;for(int i=0;i<11;i++)sum=((sum&1)?128:0)+(sum>>1)+b[i];
   if(!expected&&lfn[0]!=0&&lfn[0]!=0xffff&&sum==checksum&&!utf8(lfn,260,n->name))return 1;
   unsigned used=0;for(int i=0;i<8&&b[i]!=' ';i++)n->name[used++]=(b[12]&8)&&b[i]>='A'&&b[i]<='Z'?b[i]+32:b[i];if(b[8]!=' '){n->name[used++]='.';for(int i=8;i<11&&b[i]!=' ';i++)n->name[used++]=(b[12]&16)&&b[i]>='A'&&b[i]<='Z'?b[i]+32:b[i];}n->name[used]=0;return 1;
  }
  if(b[0]!=0x85)continue;u16 expected_sum=le16(b+2),actual_sum=set_sum(0,b,1);unsigned secondary=b[1];if(secondary<2||secondary>18)return -1;u8 stream[32];if(dir_entry(f,d,(*cookie)++,stream)!=1||stream[0]!=0xc0)return -1;
  actual_sum=set_sum(actual_sum,stream,0);unsigned chars=stream[3],parts=(chars+14)/15;if(!chars||parts+1!=secondary)return -1;u16 text[255];unsigned k=0;
  for(unsigned i=0;i<parts;i++){u8 name[32];if(dir_entry(f,d,(*cookie)++,name)!=1||name[0]!=0xc1)return -1;actual_sum=set_sum(actual_sum,name,0);for(int j=0;j<15&&k<chars;j++)text[k++]=le16(name+2+j*2);}
  if(actual_sum!=expected_sum)return -1;
  *n=(FvNode){.id=id,.start=le32(stream+20),.size=le64(stream+24),.valid=le64(stream+8),.flags=stream[1],.dir=!!(le16(b+4)&16)};
  if(n->valid>n->size||n->size>f->bytes||(n->size&&!cluster_ok(f,n->start)))return -1;if(utf8(text,chars,n->name))alias(n->name,id);return 1;
 }
}
int fv_lookup(ForeignFs*f,const FvNode*d,const char*name,FvNode*n){
 if(!f||!d||!name||!n||!d->dir||strlen(name)>=FV_NAME_BYTES)return -1;
 u64 cookie=0;int r;while((r=fv_next(f,d,&cookie,n))==1)if(eq(n->name,name))return 0;
 if(r<0||f->type!=FS_NTFS)return -1;
 /* Explicit RO stream selector; normal directory enumeration remains files,
  * not synthetic stream entries. $DATA type is optional, other types fail. */
 const char*colon=name;while(*colon&&*colon!=':')colon++;if(colon==name||!*colon)return -1;
 char base[FV_NAME_BYTES],stream[FV_NAME_BYTES];unsigned len=colon-name;memcpy(base,name,len);base[len]=0;
 const char*tail=colon+1,*end=tail;while(*end&&*end!=':')end++;
 if(*end&&!eq(end,":$DATA"))return -1;len=end-tail;
 if(!len&&!*end)return -1;memcpy(stream,tail,len);stream[len]=0;
 if(fv_lookup(f,d,base,n)||n->dir)return -1;
 if(!len)return 0; /* file::$DATA explicitly denotes unnamed DATA. */
 strset(n->stream,stream,sizeof n->stream);
 if(!f->alloc||!f->free||record(f,n->id,f->record_data,0))return -1;
 NtStream selected={0};int error=nt_open(f,n->id,f->record_data,&selected,0,n);
 if(!error){n->size=selected.size;n->valid=selected.valid;strset(n->name,name,sizeof n->name);}
 nt_close(f,&selected);return error;
}
i64 fv_read(ForeignFs*f,const FvNode*n,u64 off,void*p,size_t bytes){
 if(!f||!n||n->dir||(!p&&bytes))return -1;if(off>=n->size)return 0;bytes=MIN(bytes,n->size-off);
 if(f->type!=FS_NTFS)return cluster_read(f,n,off,p,bytes,0);
 u8*b=f->record_data;if(record(f,n->id,b,0))return -1;if(n->stream[0])return nt_stream_read(f,n,off,p,bytes,b);u64 size,valid;const u8*data,*r;unsigned nr;
 if(data_attr(f,b,&size,&data,&r,&nr,&valid))return nt_stream_read(f,n,off,p,bytes,b);
 if(size!=n->size)return -1;
 if(data){memcpy(p,data+off,bytes);return bytes;}
 size_t initialized=off>=valid?0:MIN(bytes,valid-off);if(run_read(f,r,nr,off,p,initialized))return -1;memset((u8*)p+initialized,0,bytes-initialized);return bytes;
}

int fv_mount(ForeignFs*f,void*c,u64 n,int(*read)(void*,u64,void*,size_t)){return fv_mount_alloc(f,c,n,read,NULL,NULL);}
void fv_release(ForeignFs*f){if(!f)return;if(f->free){if(f->mft_stream){nt_close(f,f->mft_stream);f->free(f->context,f->mft_stream);}if(f->record_data&&f->record_data!=f->small_record)f->free(f->context,f->record_data);if(f->large_runs)f->free(f->context,f->large_runs);}f->record_data=NULL;f->large_runs=NULL;f->mft_stream=NULL;}
