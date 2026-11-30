/* Actual runtime entry + ImageSource pins/stack + chain/role/payload + APFS
 * seal audit. Host VFS/clock/allocator boundaries are doubles, not a VM claim. */
#define IMAGE4_INTEGRATION_TEST 1
#define main ordinary_image8_manager_main
#include "image8_manager_host.c"
#undef main
#include "../fs/image4.c"
static unsigned observations;
void image4_source_observe(void){
 unsigned n=0;for(ImageSource*s=sources;s;s=s->next)n++;assert(n==3);
 for(unsigned j=0;j<3;j++)assert(image_source_native_busy(123+j));observations++;
}
void rtc(SysInfo*s){s->year=2026;s->month=11;s->day=18;s->hour=10;s->minute=30;}
static Image4Request auth_request(void){
 Image4Request q={.policy=1,.authenticated=170,.hash_segments=123,.data_bytes=456};strcpy(q.image,"/fixture");strcpy(q.manifest,"/fixture.002.dmgpart");strcpy(q.seal,"/fixture.003.dmgpart");return q;
}
static void refused(Image4Request*q){assert(fs_image4_verify(proc,q)<0&&!q->authenticated&&!q->hash_segments&&!q->data_bytes);assert(!fs_gate.depth);clean();}
int main(int argc,char**argv){
 assert(argc==4);struct stat st;input=open(argv[1],O_RDONLY);assert(input>=0&&!fstat(input,&st));input_size=st.st_size;part_count=3;
 for(unsigned j=1;j<3;j++){part_fd[j]=open(argv[j+1],O_RDONLY);assert(part_fd[j]>=0&&!fstat(part_fd[j],&st));part_size[j]=st.st_size;}
 Image4Request q=auth_request();q.policy=0;refused(&q);q=auth_request();q.image[0]='x';refused(&q);q=auth_request();q.image[sizeof q.image-1]='x';refused(&q);
 for(unsigned j=0;j<3;j++){proc[1].fd[0]=(FD){.id=1,.backend=2,.inode=123+j,.write=1};q=auth_request();refused(&q);memset(proc[1].fd,0,sizeof proc[1].fd);}
 part_fault=1;q=auth_request();refused(&q);part_fault=0;
 for(source_error=1;source_error<=2;source_error++){q=auth_request();refused(&q);}source_error=0;
 part_fault=2;q=auth_request();refused(&q);part_fault=0;
 /* Exhaust every allocation in the new wrapper/source/pinned-buffer layer.
  * Existing APFS OOM ownership has its own independent call-site sweeps. */
 for(long allowed=0;allowed<18;allowed++){budget=allowed;q=auth_request();refused(&q);}budget=-1;
 q=auth_request();assert(!fs_image4_verify(proc,&q)&&q.authenticated==1&&q.hash_segments==2001&&q.data_bytes==21069824ull);assert(!fs_gate.depth);clean();assert(observations);
#ifndef IMAGE8_HOST_ASAN
 assert(stack_seen);
#endif
 for(unsigned j=1;j<3;j++)close(part_fd[j]);close(input);
 printf("PASS runtime Image4: %u reads with all 3 native sources pinned, actual manifest/policy/caos/casy/full APFS audit (2001 segments, 21069824 bytes); writer refusal on each inode, missing ticket, I/O/tamper, first18 allocation failures, zero pins/allocations/devices on exit; real source stack in UBSan only\n",observations);
}
