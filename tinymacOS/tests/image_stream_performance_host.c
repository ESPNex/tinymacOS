/* CPU/work counters for actual immutable-stream decoder, not guest/IO latency.
 * Reuse the content oracle, allocator and source instrumentation of its gate. */
#define main stream_correctness_main
#include "image_stream_host.c"
#undef main
static u64 wall_ns(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return (u64)t.tv_sec*1000000000+t.tv_nsec;}
int main(int argc,char**argv){
 assert(argc==6);encoded=load(argv[1],&encoded_bytes);pattern=load(argv[2],&pattern_bytes);u64 decoded=strtoull(argv[3],0,10);u32 type=strtoul(argv[4],0,0);unsigned samples=strtoul(argv[5],0,10);assert(samples&&samples<=100&&decoded>=65536&&!(decoded%512));
 Image8 image={.file_bytes=encoded_bytes,.source=source};Image8Run run={.type=type,.count=decoded/512,.length=encoded_bytes},alternate=run;u8 out[65536];
 for(unsigned sample=0;sample<samples;sample++){
  assert(!owned&&!owned_bytes);allocation_calls=allocated_total_bytes=peak_bytes=largest=source_bytes=source_calls=0;
  u64 c=cpu_ns(),w=wall_ns();Image8Stream*s=image8_stream_open(&image,&run);u64 vc=cpu_ns()-c,vw=wall_ns()-w;assert(s&&source_bytes==encoded_bytes);u64 validation_bytes=source_bytes;source_bytes=source_calls=0;
  u64 fc=0,fw=0;
  for(u64 at=0;at<decoded;at+=sizeof out){size_t n=MIN((u64)sizeof out,decoded-at);c=cpu_ns();w=wall_ns();assert(!image8_stream_read(s,at,out,n));fc+=cpu_ns()-c;fw+=wall_ns()-w;check(out,at,n);}
  u64 forward_bytes=source_bytes,forward_calls=source_calls;assert(forward_bytes<=encoded_bytes);source_bytes=source_calls=0;
  c=cpu_ns();w=wall_ns();for(unsigned j=0;j<100;j++){assert(!image8_stream_read(s,decoded-64,out,64));}u64 wc=cpu_ns()-c,ww=wall_ns()-w;check(out,decoded-64,64);assert(!source_bytes);
  u64 rc=0,rw=0;u32 seed=0x83b103u;
  for(unsigned j=0;j<32;j++){seed=seed*1664525u+1013904223u;u64 at=seed%(decoded-4096);c=cpu_ns();w=wall_ns();assert(!image8_stream_read(s,at,out,4096));rc+=cpu_ns()-c;rw+=wall_ns()-w;check(out,at,4096);}
  u64 random_bytes=source_bytes;source_bytes=source_calls=0;
  assert(!image8_stream_read(s,decoded-17,out,17));check(out,decoded-17,17);source_bytes=source_calls=0;c=cpu_ns();w=wall_ns();assert(!image8_stream_read(s,0,out,4096));u64 bc=cpu_ns()-c,bw=wall_ns()-w;check(out,0,4096);u64 rewind_bytes=source_bytes;image8_stream_close(s);assert(!owned);
  /* Measured close/open descriptor-switch MODEL, not manager/container IO.
   * Each newly opened descriptor must validate its entire stream again. */
  u64 sc=0,sw=0;source_bytes=source_calls=0;
  for(unsigned j=0;j<4;j++){c=cpu_ns();w=wall_ns();s=image8_stream_open(&image,j&1?&alternate:&run);assert(s&&!image8_stream_read(s,0,out,4096));image8_stream_close(s);sc+=cpu_ns()-c;sw+=wall_ns()-w;check(out,0,4096);assert(!owned);}
  assert(source_bytes>=4ull*encoded_bytes);assert(!owned_bytes&&peak_bytes<32ull*1024*1024&&largest<16ull*1024*1024);
  printf("{\"codec\":%u,\"sample\":%u,\"decoded_bytes\":%llu,\"encoded_bytes\":%llu,\"validation_cpu_ns\":%llu,\"validation_wall_ns\":%llu,\"validation_source_bytes\":%llu,\"forward_cpu_ns\":%llu,\"forward_wall_ns\":%llu,\"forward_source_bytes\":%llu,\"forward_source_calls\":%llu,\"warm100_cpu_ns\":%llu,\"warm100_wall_ns\":%llu,\"warm_source_bytes\":0,\"random32_cpu_ns\":%llu,\"random32_wall_ns\":%llu,\"random_source_bytes\":%llu,\"rewind_cpu_ns\":%llu,\"rewind_wall_ns\":%llu,\"rewind_source_bytes\":%llu,\"switch4_model_cpu_ns\":%llu,\"switch4_model_wall_ns\":%llu,\"switch4_model_source_bytes\":%llu,\"peak_codec_bytes\":%llu,\"largest_allocation\":%llu,\"allocation_calls\":%llu,\"allocated_total_bytes\":%llu}\n",type,sample+1,(unsigned long long)decoded,(unsigned long long)encoded_bytes,(unsigned long long)vc,(unsigned long long)vw,(unsigned long long)validation_bytes,(unsigned long long)fc,(unsigned long long)fw,(unsigned long long)forward_bytes,(unsigned long long)forward_calls,(unsigned long long)wc,(unsigned long long)ww,(unsigned long long)rc,(unsigned long long)rw,(unsigned long long)random_bytes,(unsigned long long)bc,(unsigned long long)bw,(unsigned long long)rewind_bytes,(unsigned long long)sc,(unsigned long long)sw,(unsigned long long)source_bytes,(unsigned long long)peak_bytes,(unsigned long long)largest,(unsigned long long)allocation_calls,(unsigned long long)allocated_total_bytes);
 }
 free(encoded);free(pattern);return 0;
}
