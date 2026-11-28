/* SPDX-License-Identifier: MIT
 * Validated immutable-source decoding cursor. One full validation, then
 * resumable forward windows instead of whole-run decode for every 64 KiB.
 * General image8_codec_read remains strict and stateless for mutable callers.
 */
#include "image_stream.h"
#include "image_memory.h"
#define Z_PREFIX
#define Z_SOLO
#include "../vendor/zlib-1.3.1/zlib.h"
#define BZ_NO_STDIO
#include "../vendor/bzip2-1.0.8/bzlib.h"
#define XZ_USE_CRC64
#include "../vendor/xz-embedded/xz.h"
#define NDEBUG
#include "../vendor/lzfse/lzfse_internal.h"
#define LZFSE_HISTORY 262144u
#define STREAM_INPUT 4096u
#define STREAM_OUTPUT 32768u
struct Image8Stream {
 Image8*image;const Image8Run*run;u64 encoded_at,limit,produced,window_at;
 unsigned input_used,input_size,window_size;int initialized,finished,failed;
 u8 input[STREAM_INPUT],output[STREAM_OUTPUT];
 union {z_stream z;bz_stream bz;struct xz_dec*xz;} state;
 u8*ring;unsigned adc_remaining,adc_back;
 lzfse_decoder_state*fse;u8*fse_input;size_t fse_capacity;
};
static void*stream_alloc(void*context,unsigned count,unsigned size){
 (void)context;if(size&&count>~(size_t)0/size)return NULL;size_t n=(size_t)count*size;
 void*p=image_mem_alloc(n);if(p)memset(p,0,n);return p;
}
static void stream_free(void*context,void*p){(void)context;image_mem_free(p);}
static void*stream_bz_alloc(void*x,int count,int size){return count<0||size<0?NULL:stream_alloc(x,count,size);}
int image8_stream_supported(u32 type){return type==IMAGE8_ADC||type==IMAGE8_ZLIB||type==IMAGE8_BZIP2||type==IMAGE8_LZMA||type==IMAGE8_LZFSE;}
static void end_stream(Image8Stream*s){
 if(!s->initialized)return;
 switch(s->run->type){case IMAGE8_ZLIB:inflateEnd(&s->state.z);break;case IMAGE8_BZIP2:BZ2_bzDecompressEnd(&s->state.bz);break;case IMAGE8_LZMA:xz_dec_end(s->state.xz);break;}
 s->initialized=0;
}
void image8_stream_close(Image8Stream*s){if(s){end_stream(s);image_mem_free(s->ring);image_mem_free(s->fse);image_mem_free(s->fse_input);image_mem_free(s);}}
static int restart_stream(Image8Stream*s){
 end_stream(s);memset(&s->state,0,sizeof s->state);s->encoded_at=s->produced=s->window_at=0;
 s->input_used=s->input_size=s->window_size=s->adc_remaining=s->adc_back=0;s->finished=0;
 int result=0;
 switch(s->run->type){
 case IMAGE8_ZLIB:s->state.z=(z_stream){.zalloc=stream_alloc,.zfree=stream_free};result=inflateInit(&s->state.z)!=Z_OK;break;
 case IMAGE8_BZIP2:s->state.bz=(bz_stream){.bzalloc=stream_bz_alloc,.bzfree=stream_free};result=BZ2_bzDecompressInit(&s->state.bz,0,1)!=BZ_OK;break;
 case IMAGE8_LZMA:xz_crc32_init();xz_crc64_init();s->state.xz=xz_dec_init(XZ_DYNALLOC,0xffffffffu);result=!s->state.xz;break;
 case IMAGE8_LZFSE:memset(s->fse,0,sizeof *s->fse);s->fse->src=s->fse->src_begin=s->fse->src_end=s->fse_input;
  s->fse->dst=s->fse->dst_begin=s->ring;s->fse->dst_end=s->ring+STREAM_OUTPUT;break;
 case IMAGE8_ADC:break;
 default:result=1;
 }
 if(result){s->failed=1;return -1;}s->initialized=1;return 0;
}
Image8Stream*image8_stream_open(Image8*i,const Image8Run*r){
 if(!i||!i->source||!r||!image8_stream_supported(r->type)||!r->count||r->count>IMAGE8_ADDRESS_LIMIT/512||!r->length||r->offset>i->file_bytes||r->length>i->file_bytes-r->offset)return NULL;
 Image8Stream*s=image_mem_alloc(sizeof *s);if(!s)return NULL;memset(s,0,sizeof *s);s->image=i;s->run=r;s->limit=r->count*512;
 if(r->type==IMAGE8_ADC){s->ring=image_mem_alloc(65536);if(!s->ring)goto bad;}
 if(r->type==IMAGE8_LZFSE){
  s->fse_capacity=65536;s->fse=image_mem_alloc(sizeof *s->fse);s->fse_input=image_mem_alloc(s->fse_capacity);s->ring=image_mem_alloc(LZFSE_HISTORY+STREAM_OUTPUT);
  if(!s->fse||!s->fse_input||!s->ring)goto bad;
 }
 /* Source immutability is a required lifetime contract, NOT inferred from
  * the presence of CRC metadata. Even images without checksums are decoded
  * completely once for token/length/end/embedded checksum validation. */
 u32 ignored;if(image8_codec_crc(i,r,&ignored)||restart_stream(s))goto bad;return s;
bad:image8_stream_close(s);return NULL;
}
static int refill(Image8Stream*s){
 if(s->input_used<s->input_size)return 1;
 s->input_used=s->input_size=0;if(s->encoded_at==s->run->length)return 0;
 unsigned n=MIN((u64)sizeof s->input,s->run->length-s->encoded_at);
 if(s->image->source(s->image->context,s->run->offset+s->encoded_at,s->input,n))return -1;
 s->input_size=n;s->encoded_at+=n;return 1;
}
static int stream_byte(Image8Stream*s){return refill(s)<=0?-1:s->input[s->input_used++];}
static int adc_step(Image8Stream*s,unsigned*got,int*ended){
 unsigned n=0;while(n<sizeof s->output){
  if(!s->adc_remaining){
   int available=refill(s);if(available<0)return -1;if(!available){*ended=1;break;}
   int op=stream_byte(s);if(op<0)return -1;unsigned count,back=0;
   if(op&128)count=(op&127)+1;
   else if(op&64){int a=stream_byte(s),b=stream_byte(s);if(a<0||b<0)return -1;count=(op&63)+4;back=a*256+b+1;}
   else{int a=stream_byte(s);if(a<0)return -1;count=((op&63)>>2)+3;back=(op&3)*256+a+1;}
   u64 at=s->produced+n;if(count>s->limit-at||(back&&back>at))return -1;
   s->adc_remaining=count;s->adc_back=back;
  }
  u64 at=s->produced+n;int value=s->adc_back?s->ring[(at-s->adc_back)&65535]:stream_byte(s);if(value<0)return -1;
  s->output[n++]=value;s->ring[at&65535]=value;s->adc_remaining--;
 }*got=n;return 0;
}
/* FSE needs a complete encoded block, not a complete run. Retain its entropy
 * state and a sliding maximum-distance history across output windows. Grow
 * only the encoded block buffer if upstream cannot progress with a full one. */
static int fse_pump(Image8Stream*s){
 lzfse_decoder_state*f=s->fse;
 for(;;){
  size_t keep=MIN((u64)LZFSE_HISTORY,s->produced);memmove(s->ring,f->dst-keep,keep);
  f->dst_begin=s->ring;f->dst=s->ring+keep;f->dst_end=f->dst+STREAM_OUTPUT;
  size_t left=f->src_end-f->src;
  if(left<s->fse_capacity&&s->encoded_at<s->run->length){
   memmove(s->fse_input,f->src,left);size_t take=MIN((u64)(s->fse_capacity-left),s->run->length-s->encoded_at);
   if(s->image->source(s->image->context,s->run->offset+s->encoded_at,s->fse_input+left,take))return -1;
   s->encoded_at+=take;f->src=f->src_begin=s->fse_input;f->src_end=s->fse_input+left+take;
  }
  const u8*before_src=f->src;u8*before_dst=f->dst;int result=lzfse_decode(f);size_t got=f->dst-before_dst;
  if(got>s->limit-s->produced)return -1;
  s->window_at=s->produced;s->window_size=got;s->produced+=got;
  if(result==LZFSE_STATUS_OK){
   if(!f->end_of_stream||s->produced!=s->limit||f->src!=f->src_end||s->encoded_at!=s->run->length)return -1;
   s->finished=1;
  }else if(result!=LZFSE_STATUS_DST_FULL&&result!=LZFSE_STATUS_SRC_EMPTY)return -1;
  if(got){memcpy(s->output,before_dst,got);return 1;}if(s->finished)return 0;
  if(before_src==f->src){
   if(s->encoded_at==s->run->length)return -1;
   if((size_t)(f->src_end-f->src)==s->fse_capacity){
    size_t extra=MIN((u64)s->fse_capacity,s->run->length-s->encoded_at);
    if(!extra||extra>~(size_t)0-s->fse_capacity)return -1;
    size_t next=s->fse_capacity+extra;u8*grown=image_mem_alloc(next);if(!grown)return -1;
    memcpy(grown,f->src,s->fse_capacity);image_mem_free(s->fse_input);s->fse_input=grown;
    f->src=f->src_begin=grown;f->src_end=grown+s->fse_capacity;s->fse_capacity=next;
   }
  }
 }
}
/* Returns 1 for a new output window, 0 for clean EOF, -1 for an error.
 * All progress/length/trailing checks remain enforced on the second pass. */
static int pump(Image8Stream*s){
 if(s->finished)return 0;
 if(s->run->type==IMAGE8_LZFSE){int result=fse_pump(s);if(result<0)goto bad;return result;}
 for(;;){
  if(refill(s)<0)goto bad;unsigned before=s->input_used,got=0;int ended=0;
  switch(s->run->type){
  case IMAGE8_ADC:if(adc_step(s,&got,&ended))goto bad;break;
  case IMAGE8_ZLIB:{z_stream*z=&s->state.z;z->next_in=s->input+s->input_used;z->avail_in=s->input_size-s->input_used;z->next_out=s->output;z->avail_out=sizeof s->output;
   int result=inflate(z,Z_NO_FLUSH);s->input_used=s->input_size-z->avail_in;got=sizeof s->output-z->avail_out;ended=result==Z_STREAM_END;if(result!=Z_OK&&!ended)goto bad;break;}
  case IMAGE8_BZIP2:{bz_stream*b=&s->state.bz;b->next_in=(char*)s->input+s->input_used;b->avail_in=s->input_size-s->input_used;b->next_out=(char*)s->output;b->avail_out=sizeof s->output;
   int result=BZ2_bzDecompress(b);s->input_used=s->input_size-b->avail_in;got=sizeof s->output-b->avail_out;ended=result==BZ_STREAM_END;if(result!=BZ_OK&&!ended)goto bad;break;}
  case IMAGE8_LZMA:{struct xz_buf b={.in=s->input,.in_pos=s->input_used,.in_size=s->input_size,.out=s->output,.out_size=sizeof s->output};
   enum xz_ret result=xz_dec_run(s->state.xz,&b);s->input_used=b.in_pos;got=b.out_pos;ended=result==XZ_STREAM_END;if(result!=XZ_OK&&!ended)goto bad;break;}
  default:goto bad;
  }
  if(got>s->limit-s->produced)goto bad;
  s->window_at=s->produced;s->window_size=got;s->produced+=got;
  if(ended){if(s->produced!=s->limit||s->encoded_at!=s->run->length||s->input_used!=s->input_size)goto bad;s->finished=1;}
  if(got)return 1;if(ended)return 0;if(before==s->input_used)goto bad;
 }
bad:s->failed=1;s->window_size=0;return -1;
}
int image8_stream_read(Image8Stream*s,u64 off,void*out,size_t n){
 if(!s||s->failed||(!out&&n)||off>s->limit||n>s->limit-off)return -1;if(!n)return 0;
 if(off<s->window_at&&restart_stream(s))return -1;
 u8*p=out;while(n){
  if(off>=s->window_at&&off-s->window_at<s->window_size){
   unsigned at=off-s->window_at;size_t take=MIN(n,s->window_size-at);memcpy(p,s->output+at,take);p+=take;off+=take;n-=take;
  }else{int result=pump(s);if(result<=0)return -1;}
 }return 0;
}
