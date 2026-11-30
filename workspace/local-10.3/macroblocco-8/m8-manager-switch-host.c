/* Actual manager/source/run selection, not a decoder-descriptor model.
 * Compile the shipping manager host boundary doubles unchanged. Heap counters
 * below wrap requested calloc payload bytes in that host allocation domain;
 * not physical RAM/RSS or a hardware latency benchmark. */
#define main original_manager_main
#include "/home/user/tinymacOS/tests/image8_manager_host.c"
#undef main
#include <time.h>
typedef struct Meter {struct Meter*next;void*p;size_t n;} Meter;
static Meter*meters;static u64 heap_now,heap_peak,alloc_calls;
void*__real_calloc(size_t,size_t);void __real_free(void*);
void*__wrap_calloc(size_t n,size_t width){
 if(width&&n>SIZE_MAX/width)return NULL;void*p=__real_calloc(n,width);if(!p)return NULL;Meter*m=malloc(sizeof *m);assert(m);*m=(Meter){meters,p,n*width};meters=m;heap_now+=m->n;heap_peak=MAX(heap_peak,heap_now);alloc_calls++;return p;
}
void __wrap_free(void*p){Meter**at=&meters;while(*at&&(*at)->p!=p)at=&(*at)->next;if(*at){Meter*m=*at;*at=m->next;assert(heap_now>=m->n);heap_now-=m->n;__real_free(m);}__real_free(p);}
static int oracle;static u8 received[4096],expected[4096];
static u64 cpu(void){struct timespec t;assert(!clock_gettime(CLOCK_PROCESS_CPUTIME_ID,&t));return (u64)t.tv_sec*1000000000ull+t.tv_nsec;}
static void exact(ImageCache*c,u64 at,size_t n){assert(n<=sizeof received);assert(pread(oracle,expected,n,at)==(ssize_t)n);assert(!image8_read(&c->image,at,received,n));assert(!memcmp(received,expected,n));}
int main(int argc,char**argv){
 assert(argc==4);unsigned repeats=strtoul(argv[3],NULL,10);assert(repeats==1||repeats==5);input=open(argv[1],O_RDONLY);oracle=open(argv[2],O_RDONLY);struct stat st;assert(input>=0&&oracle>=0&&!fstat(input,&st));input_size=st.st_size;
 const char*names[]={"adc","zlib","bzip","xz","lzfse"};ImageRequest q;
 for(unsigned trial=0;trial<repeats;trial++){
  u64 begin=cpu();assert(!request(IMAGE_ATTACH,-1,&q));u64 attach=cpu()-begin;int id=q.disk;ImageCache*c=caches;assert(c&&c->image.runs==10);
  /* A fresh switch to the last distinct run must fail honestly on OOM,
   * retain the already-published immutable device, and succeed after retry. */
  const Image8Run*oom=image8_run(&c->image,9);budget=0;assert(image8_read(&c->image,oom->sector*512+oom->count*512-4096,received,4096)<0);budget=-1;exact(c,oom->sector*512+oom->count*512-4096,4096);
  for(unsigned order=0;order<5;order++){
   unsigned codec=(order+trial)%5;const Image8Run*r=image8_run(&c->image,codec),*twin=image8_run(&c->image,codec+5);assert(r&&twin&&r->type==twin->type&&r!=twin&&r->count*512>262144);
   u64 calls=backing_calls,bytes=backing_bytes;heap_peak=heap_now;alloc_calls=0;u64 at=r->sector*512+131072;
   begin=cpu();exact(c,at,4096);u64 initial=cpu()-begin;
   u64 warm_before=backing_calls;begin=cpu();exact(c,at,4096);u64 warm=cpu()-begin;assert(backing_calls==warm_before);
   /* Both accesses miss decoded windows at the second offset; stream_run
    * must be replaced by each actual Image8Run identity, even same codec. */
   begin=cpu();exact(c,twin->sector*512+196608,4096);assert(c->stream_run==twin);exact(c,r->sector*512+r->count*512-4096,4096);assert(c->stream_run==r);u64 switched=cpu()-begin;
   unsigned seed=1234567+codec+trial*13;begin=cpu();for(unsigned j=0;j<32;j++){seed=seed*1664525u+1013904223u;u64 offset=seed%(r->count*512-4096+1);exact(c,r->sector*512+offset,4096);}exact(c,r->sector*512,4096);u64 random=cpu()-begin;
   printf("{\"codec\":\"%s\",\"sample\":%u,\"mixed_attach_cpu_ns\":%llu,\"initial_window_cpu_ns\":%llu,\"warm_cpu_ns\":%llu,\"actual_run_switch_cpu_ns\":%llu,\"random32_rewind_cpu_ns\":%llu,\"source_calls\":%llu,\"source_bytes\":%llu,\"peak_managed_heap_bytes\":%llu,\"allocation_calls\":%llu}\n",names[codec],trial+1,(unsigned long long)attach,(unsigned long long)initial,(unsigned long long)warm,(unsigned long long)switched,(unsigned long long)random,(unsigned long long)(backing_calls-calls),(unsigned long long)(backing_bytes-bytes),(unsigned long long)heap_peak,(unsigned long long)alloc_calls);fflush(stdout);
  }
  assert(image8_read(&c->image,c->image.bytes,received,1)<0);assert(!request(IMAGE_DETACH,id,&q));clean();assert(!heap_now&&!meters);
 }
 close(input);close(oracle);return 0;
}
