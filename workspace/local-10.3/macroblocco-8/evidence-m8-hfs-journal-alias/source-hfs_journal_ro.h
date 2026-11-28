/* SPDX-License-Identifier: MIT
 * Original read-only HFS+ journal overlay. Layout reference: Apple TN1150,
 * hfs_format.h/hfs_journal.h. No Apple source code is included or linked.
 * Only the committed header [start,end) range is used; malformed/incomplete
 * ranges fail closed, never replay a guessed prefix or write to ForeignIo.
 * Memory holds extent descriptors, not transaction/volume payloads. Caller
 * freezes/serializes the source for the entire public volume operation.
 */
typedef struct HJournalExtent {struct HJournalExtent*next;u64 target,source;u32 bytes;} HJournalExtent;
typedef struct HJournal {u64 offset,size;u32 unit,header;HJournalExtent*first,*last;int enabled;} HJournal;
static u64 hj_int(const u8*p,unsigned n,int little){u64 v=0;for(unsigned j=0;j<n;j++)v=v<<8|p[little?n-1-j:j];return v;}
/* Format-defined rolling checksum, streamed to keep stack/heap bounded. */
static u32 hj_sum(u32 value,const u8*p,size_t n){for(size_t j=0;j<n;j++)value=(value<<8)^(value+p[j]);return value;}
static int hj_raw(Hfs*h,u64 at,void*p,size_t n){return at>h->bytes||n>h->bytes-at?-1:hread_io(h->io,h->base+at,p,n);}
static u64 hj_advance(HJournal*j,u64 at,u64 n){return j->header+(at-j->header+n)%(j->size-j->header);}
static int hj_ring(Hfs*h,HJournal*j,u64 at,void*p,size_t n){
 if(at<j->header||at>=j->size||n>j->size-j->header)return -1;
 while(n){size_t take=MIN((u64)n,j->size-at);if(hj_raw(h,j->offset+at,p,take))return -1;n-=take;p=(u8*)p+take;at=j->header;}return 0;
}
static void hj_close(Hfs*h){HJournal*j=h->journal;if(!j)return;HJournalExtent*e=j->first;while(e){HJournalExtent*next=e->next;h->io->free(h->io->context,e);e=next;}h->io->free(h->io->context,j);h->journal=NULL;}
static int hj_open(Hfs*h,const u8*vh){
 u32 attributes=hb4(vh+4);if(attributes&(1u<<11))return -1;
 if(!(attributes&(1u<<13)))return attributes&(1u<<8)?0:-1;
 u32 block=hb4(vh+40),blocks=hb4(vh+44),info=hb4(vh+12);u8 b[512];
 if(block<512||(block&(block-1))||block>1048576||!blocks||(u64)blocks*block>h->bytes||!info||info>=blocks||hj_raw(h,(u64)info*block,b,sizeof b)||hb4(b)!=1)return -1;
 HJournal*j=h->io->alloc(h->io->context,sizeof *j);if(!j)return -1;memset(j,0,sizeof *j);h->journal=j;
 j->offset=hb8(b+36);j->size=hb8(b+44);
 if(j->offset%512||j->size<1024||j->offset>h->bytes||j->size>h->bytes-j->offset||j->offset<1536||((u64)info*block<j->offset+j->size&&(u64)(info+1)*block>j->offset)||hj_raw(h,j->offset,b,sizeof b))return -1;
 int le=hj_int(b+4,4,1)==0x12345678;if(hj_int(b+4,4,le)!=0x12345678||hj_int(b,4,le)!=0x4a4e4c78)return -1;
 u32 expected=hj_int(b+36,4,le);memset(b+36,0,4);if(~hj_sum(0,b,44)!=expected||hj_int(b+24,8,le)!=j->size)return -1;
 u64 start=hj_int(b+8,8,le),end=hj_int(b+16,8,le);u32 blhdr=hj_int(b+32,4,le);j->header=j->unit=hj_int(b+40,4,le);
 if(j->unit<512||j->unit>1048576||(j->unit&(j->unit-1))||j->size%j->unit||j->size<=j->unit||blhdr<512||blhdr%j->unit||blhdr>j->size-j->unit||start<j->unit||start>j->size||end<j->unit||end>j->size||start%j->unit||end%j->unit)return -1;
 if(start==j->size)start=j->unit;if(end==j->size)end=j->unit;
 u64 remaining=end>=start?end-start:j->size-start+end-j->unit;u32 sequence=0;int first=1;
 while(remaining){
  u8 header[32];if(remaining<blhdr||hj_ring(h,j,start,header,sizeof header))return -1;
  expected=hj_int(header+8,4,le);memset(header+8,0,4);if(~hj_sum(0,header,sizeof header)!=expected)return -1;
  u32 max=hj_int(header,2,le),count=hj_int(header+2,2,le),used=hj_int(header+4,4,le),flags=hj_int(header+12,4,le),seq=hj_int(header+28,4,le);
  if(flags&~3u||!count||count>max||max>(blhdr-16)/16||used<blhdr||used>remaining||used%j->unit||(first&&flags&&!(flags&2)))return -1;
  if(!first&&sequence&&seq&&(flags&2?seq!=(u32)(sequence+1):seq!=sequence))return -1;sequence=seq;first=0;
  u64 cursor=hj_advance(j,start,blhdr),consumed=blhdr;
  for(u32 index=1;index<count;index++){
   u8 entry[16];if(hj_ring(h,j,hj_advance(j,start,16+(u64)index*16),entry,sizeof entry))return -1;
   u64 number=hj_int(entry,8,le);u32 size=hj_int(entry+8,4,le),checksum=hj_int(entry+12,4,le);
   if(!size||size%j->unit||size>used-consumed)return -1;
   if(number!=~(u64)0){
    if(number>h->bytes/j->unit)return -1;u64 target=number*j->unit;
    if(size>h->bytes-target||(target<j->offset+j->size&&target+size>j->offset)||(target<(u64)(info+1)*block&&target+size>(u64)info*block))return -1;
    /* Validate all advertised bytes even for obsolete mappings. A later
     * overwrite must not hide a corrupted committed transaction. */
    u32 sum=0;for(u64 at=0;at<size;){size_t take=MIN((u64)sizeof b,size-at);if(hj_ring(h,j,hj_advance(j,cursor,at),b,take))return -1;sum=hj_sum(sum,b,take);at+=take;}
    if((flags&1)&&checksum&&~sum!=checksum)return -1;
    HJournalExtent*e=h->io->alloc(h->io->context,sizeof *e);if(!e)return -1;*e=(HJournalExtent){.target=target,.source=cursor,.bytes=size};if(j->last)j->last->next=e;else j->first=e;j->last=e;
   }
   cursor=hj_advance(j,cursor,size);consumed+=size;
  }
  if(consumed!=used)return -1;remaining-=used;start=hj_advance(j,start,used);
 }
 if(start!=end)return -1;j->enabled=1;return 0;
}
static int hj_read(Hfs*h,u64 at,void*p,size_t n){
 if(hj_raw(h,at,p,n))return -1;HJournal*j=h->journal;if(!j||!j->enabled)return 0;
 /* Chronological application gives exact last-writer-wins for partial and
  * overlapping extents, including wrapped journal payloads. */
 for(HJournalExtent*e=j->first;e;e=e->next){u64 first=MAX(at,e->target),end=MIN(at+n,e->target+e->bytes);if(first<end&&hj_ring(h,j,hj_advance(j,e->source,first-e->target),(u8*)p+(first-at),end-first))return -1;}return 0;
}
