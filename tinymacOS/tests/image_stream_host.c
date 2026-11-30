/* Actual bounded cursor and strict codecs on separately generated streams.
 * Counters measure source callbacks/bytes, NOT guest wall-clock latency. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "image_stream.h"
static u8*encoded,*pattern;static size_t encoded_bytes,pattern_bytes;
static u64 source_bytes,source_calls,owned_bytes,peak_bytes,largest,allocation_calls,allocated_total_bytes;static long owned,budget=-1;static int io_failure;
typedef struct {u64 bytes,magic;} Allocation;
void*image_mem_alloc(size_t n){
 if(!budget)return NULL;if(budget>0)budget--;if(n>~(size_t)0-sizeof(Allocation))return NULL;
 Allocation*a=calloc(1,sizeof *a+n);if(!a)return NULL;*a=(Allocation){n,0x53545245414d3833ull};owned++;allocation_calls++;allocated_total_bytes+=n;owned_bytes+=n;peak_bytes=MAX(peak_bytes,owned_bytes);largest=MAX(largest,n);return a+1;
}
void image_mem_free(void*p){if(p){Allocation*a=(Allocation*)p-1;assert(a->magic==0x53545245414d3833ull&&owned&&owned_bytes>=a->bytes);owned--;owned_bytes-=a->bytes;a->magic=0;free(a);}}
void retail_stop(void){abort();}
static int source(void*x,u64 at,void*out,size_t n){(void)x;if(io_failure||at>encoded_bytes||n>encoded_bytes-at)return -1;source_calls++;source_bytes+=n;memcpy(out,encoded+at,n);return 0;}
static u8*load(const char*path,size_t*size){FILE*f=fopen(path,"rb");assert(f&&!fseek(f,0,SEEK_END));long n=ftell(f);assert(n>0);rewind(f);u8*p=malloc(n+1);assert(p&&fread(p,1,n,f)==(size_t)n);fclose(f);*size=n;return p;}
static void check(const u8*p,u64 at,size_t n){for(size_t j=0;j<n;j++)assert(p[j]==pattern[(at+j)%pattern_bytes]);}
static u64 cpu_ns(void){struct timespec t;assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t));return (u64)t.tv_sec*1000000000+t.tv_nsec;}
int main(int argc,char**argv){
 assert(argc==6);encoded=load(argv[1],&encoded_bytes);pattern=load(argv[2],&pattern_bytes);u64 decoded=strtoull(argv[3],NULL,10);u32 type=strtoul(argv[4],NULL,0);assert(decoded&&!(decoded%512));int large=!strcmp(argv[5],"large");
 Image8 image={.file_bytes=encoded_bytes,.source=source};Image8Run run={.type=type,.count=decoded/512,.length=encoded_bytes};u8 out[65536];
 assert(image8_stream_supported(type)&&!image8_stream_supported(IMAGE8_RAW));
 u64 started=cpu_ns();Image8Stream*s=image8_stream_open(&image,&run);u64 validation_cpu=cpu_ns()-started;assert(s&&source_bytes==encoded_bytes);u64 validation=source_bytes;source_bytes=source_calls=0;
 u64 incremental_cpu=0,first8_cpu=0;
 for(u64 at=0;at<decoded;){size_t n=MIN((u64)sizeof out,decoded-at);started=cpu_ns();assert(!image8_stream_read(s,at,out,n));u64 elapsed=cpu_ns()-started;incremental_cpu+=elapsed;if(at<8ull*sizeof out)first8_cpu+=elapsed;check(out,at,n);at+=n;}
 u64 incremental=source_bytes,incremental_calls=source_calls;assert(incremental<=encoded_bytes);source_bytes=0;
 assert(!image8_stream_read(s,decoded-17,out,17)&&!source_bytes);check(out,decoded-17,17);
 assert(!image8_stream_read(s,decoded,NULL,0));assert(image8_stream_read(s,decoded,out,1)<0);assert(image8_stream_read(s,~(u64)0,out,2)<0);
 /* A backward seek restarts the decoder prefix, never a fresh whole-run validation. */
 source_bytes=0;assert(!image8_stream_read(s,123,out,31));check(out,123,31);u64 prefix=source_bytes;assert(prefix<encoded_bytes);
 assert(!image8_stream_read(s,decoded-17,out,17));check(out,decoded-17,17);
 /* Rewind outside the current output window then fail source I/O: poisoned,
  * no later call may report a successful partial or cached output. */
 io_failure=1;assert(image8_stream_read(s,0,out,1)<0);io_failure=0;assert(image8_stream_read(s,0,out,1)<0);
 image8_stream_close(s);assert(!owned&&!owned_bytes);assert(peak_bytes<32ull*1024*1024&&largest<16ull*1024*1024);
 source_bytes=source_calls=0;u64 stateless_cpu=0;for(unsigned j=0;j<8;j++){started=cpu_ns();assert(!image8_codec_read(&image,&run,(u64)j*sizeof out,out,sizeof out));stateless_cpu+=cpu_ns()-started;check(out,(u64)j*sizeof out,sizeof out);}u64 stateless=source_bytes;assert(stateless==8ull*encoded_bytes);assert(!owned);
 /* Even a first-byte request is impossible before full tail validation. */
 size_t old=encoded_bytes;encoded_bytes--;image.file_bytes=encoded_bytes;run.length=encoded_bytes;assert(!image8_stream_open(&image,&run)&&!owned);encoded_bytes=old;image.file_bytes=old;run.length=old;
 encoded[old]=0;encoded_bytes++;image.file_bytes=encoded_bytes;run.length=encoded_bytes;assert(!image8_stream_open(&image,&run)&&!owned);encoded_bytes=old;image.file_bytes=old;run.length=old;
 Image8Run bad=run;bad.offset=old+1;assert(!image8_stream_open(&image,&bad));
 if(!large){
  int reached=0;for(long allowed=0;allowed<64;allowed++){budget=allowed;s=image8_stream_open(&image,&run);if(s){budget=-1;image8_stream_close(s);reached=1;assert(!owned);break;}assert(!owned&&!owned_bytes);}assert(reached);budget=-1;
  /* Also cover allocation failure while initializing a decoder on rewind. */
  s=image8_stream_open(&image,&run);assert(s);assert(!image8_stream_read(s,decoded-17,out,17));budget=0;int result=image8_stream_read(s,0,out,1);if(type!=IMAGE8_ADC&&type!=IMAGE8_LZFSE)assert(result<0);budget=-1;image8_stream_close(s);assert(!owned);
 }
 printf("PASS stream type 0x%x: decoded=%llu validation_input=%llu incremental_input=%llu incremental_calls=%llu stateless_8_windows_input=%llu rewind_prefix_input=%llu peak_codec_bytes=%llu; exact content, tail-before-publish, OOB/I/O/OOM/cleanup; not guest latency\n",type,(unsigned long long)decoded,(unsigned long long)validation,(unsigned long long)incremental,(unsigned long long)incremental_calls,(unsigned long long)stateless,(unsigned long long)prefix,(unsigned long long)peak_bytes);
 printf("CPU sample host sanitized process ns: validation=%llu incremental_full=%llu incremental_first8=%llu stateless_same8=%llu; decode calls only, excludes content comparison, includes allocator/source callback; single sample, not unsanitized guest performance\n",(unsigned long long)validation_cpu,(unsigned long long)incremental_cpu,(unsigned long long)first8_cpu,(unsigned long long)stateless_cpu);
 free(encoded);free(pattern);
}
