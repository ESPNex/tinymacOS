/* M8.1 integration: actual manager + ImageSource + parser/codecs + ISO
 * readers. Host file/registry/lock boundaries are doubles, NOT guest proof. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../kernel/k.h"
static void host_lock(RecSpin*s,u32*f){*f=s->depth?0:0x200;s->depth++;}
static void host_unlock(RecSpin*s,u32 f){(void)f;assert(s->depth>0);s->depth--;}
#define rec_lock host_lock
#define rec_unlock host_unlock
#include "../fs/image_source.c"
#include "../fs/images.c"
Process proc[NPROC];RecSpin fs_gate;
static int input;static u64 input_size;static const char*request_path="/fixture";static int part_fd[3];static u64 part_size[3];static unsigned part_count=1;static int part_fault;static long owned,budget=-1;static int source_error,registry_error,detach_error,busy,refreshes,stack_seen;
static unsigned serial_id=8;static u64 backing_bytes,backing_calls;
typedef struct {int id;void*context;u64 size;int(*read)(void*,u64,void*,size_t);} Device;
static Device devices[32];
void*image_mem_alloc(size_t n){if(!budget)return NULL;if(budget>0)budget--;void*p=calloc(1,n);if(p)owned++;return p;}
void image_mem_free(void*p){if(p){assert(owned>0);owned--;free(p);}}
u64 page_get(void){return (u64)image_mem_alloc(4096);}void page_put(u64 p){image_mem_free((void*)p);}
void retail_stop(void){abort();}
static int part_by_path(const char*p){if(!strcmp(p,request_path))return 0;if(!strcmp(p,"/fixture.tier2")&&part_count==2)return 1;if(!strcmp(request_path,"/._fixture")&&!strcmp(p,"/fixture"))return part_count>1?1:-1;for(unsigned j=1;j<part_count;j++){char name[64];snprintf(name,sizeof name,"/fixture.%03u.%s",j+1,strstr(request_path,".001.dmg")?"dmg":"dmgpart");if(!strcmp(p,name))return j;}return -1;}
int fs_stat(const char*path,Dirent*e){int part=part_by_path(path);if(part<0||(part_fault==1&&part==1))return -1;memset(e,0,sizeof *e);e->size=part?part_size[part]:input_size;return 0;}
int fs_open(Process*p,const char*path,int write){int part=part_by_path(path);assert(!write&&part>=0);for(int j=0;j<12;j++)if(!p->fd[j].id){p->fd[j]=(FD){.id=1,.backend=2,.inode=123+part};return j;}return -1;}
int fs_close(Process*p,int fd){memset(p->fd+fd,0,sizeof(FD));return 0;}
int fs2_seek(Process*p,int fd,u64 at){unsigned part=p->fd[fd].inode-123;u64 size=part?part_size[part]:input_size;if(part>=part_count||at>size)return -1;p->fd[fd].at=at;return 0;}
int fs2_read(Process*p,int fd,void*out,int n){
#ifdef IMAGE4_INTEGRATION_TEST
 extern void image4_source_observe(void);image4_source_observe();
#endif
 char marker;
#ifndef IMAGE8_HOST_ASAN
 for(ImageSource*s=sources;s;s=s->next)if(s->reader==p){assert((u8*)&marker>=(u8*)s->stack&&(u8*)&marker<(u8*)s->stack+SOURCE_STACK_BYTES);stack_seen++;}
#else
 (void)marker;
#endif
 if(source_error==1)return -1;FD*f=p->fd+fd;unsigned part=f->inode-123;assert(part<part_count);u64 size=part?part_size[part]:input_size;if((u64)n>size-f->at)n=size-f->at;
 if(source_error==2&&!part&&f->at<=100*4096ull&&f->at+(u64)n>100*4096ull)return -1;
 int got=pread(part?part_fd[part]:input,out,n,f->at);backing_calls++;if(got>0){
 if(part==1&&part_fault>=2){
  u64 off=part_size[part]-512+(part_fault==2?64:part_fault==3?59:part_fault==4?23:part_fault==6?32:224);
  if(part_fault==5)off=20;
  if(off>=f->at&&off-f->at<(unsigned)got)((u8*)out)[off-f->at]^=0x7f;
 }
 f->at+=got;backing_bytes+=got;}return got;
}
#ifdef IMAGE8_HOST_ASAN
/* ASan memory pass stays on its instrumented host stack. A separate UBSan
 * pass below exercises the genuine supervisor-stack trampoline. */
i64 image_source_stack_call(void*stack,i64(*fn)(void*),void*arg){(void)stack;return fn(arg);}
#endif
int vol_source_open(const char*p,const Process*q,int n,ForeignIo*i,char path[PATHLEN],int*t,int*d){(void)p;(void)q;(void)n;(void)i;(void)path;(void)t;(void)d;return -1;}
void vol_source_close(ForeignIo*i){(void)i;abort();}
void vol_refresh(void){refreshes++;}
int vol_disk_busy(int disk,const Process*p,int n){(void)disk;(void)p;(void)n;return busy;}
int block_image_add(void*x,u64 size,int(*read)(void*,u64,void*,size_t)){
 if(registry_error)return -1;for(unsigned j=0;j<COUNT(devices);j++)if(!devices[j].context){devices[j]=(Device){serial_id++,x,size,read};return devices[j].id;}return -1;
}
int block_image_remove(int id){if(detach_error)return -1;for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].context&&devices[j].id==id){memset(devices+j,0,sizeof(Device));return 0;}return -1;}
static int request(int operation,int disk,ImageRequest*q){memset(q,0,sizeof *q);q->operation=operation;q->disk=disk;strcpy(q->path,request_path);int r=fs_image_manage(proc,q);assert(!fs_gate.depth);return r;}
static void clean(void){assert(!owned&&!sources&&!caches&&!probing&&!image_source_native_busy(123));for(unsigned j=0;j<COUNT(devices);j++)assert(!devices[j].context);}
static int io(void*x,u64 l,u32 n,void*out){Device*d=x;return d->read(d->context,l*512,out,n*512);}
int main(int argc,char**argv){
 assert(argc==3);input=open(argv[1],O_RDONLY);assert(input>=0);struct stat st;assert(!fstat(input,&st));input_size=st.st_size;ImageRequest q;
 if(!strcmp(argv[2],"segments")){
  size_t len=strlen(argv[1]);int legacy=len>=8&&!strcmp(argv[1]+len-8,".001.dmg");request_path=legacy?"/fixture.001.dmg":"/fixture.dmg";part_count=3;
  for(unsigned j=1;j<part_count;j++){char name[4096];assert(len<sizeof name-32);memcpy(name,argv[1],len-(legacy?8:4));snprintf(name+len-(legacy?8:4),32,".%03u.%s",j+1,legacy?"dmg":"dmgpart");part_fd[j]=open(name,O_RDONLY);assert(part_fd[j]>=0&&!fstat(part_fd[j],&st));part_size[j]=st.st_size;}
 }
 int fusion=!strncmp(argv[2],"fusion",6);
 if(fusion&&!strstr(argv[2],"missing")){char name[4096];snprintf(name,sizeof name,"%s.tier2",argv[1]);part_fd[1]=open(name,O_RDONLY);assert(part_fd[1]>=0&&!fstat(part_fd[1],&st));part_size[1]=st.st_size;part_count=2;}
 int paired=!strncmp(argv[2],"double",6);
 if(paired){request_path="/._fixture";if(strcmp(argv[2],"double-missing")){char name[4096];strcpy(name,argv[1]);char*leaf=strrchr(name,'/');leaf=leaf?leaf+1:name;assert(!strncmp(leaf,"._",2));memmove(leaf,leaf+2,strlen(leaf+2)+1);part_fd[1]=open(name,O_RDONLY);assert(part_fd[1]>=0&&!fstat(part_fd[1],&st));part_size[1]=st.st_size;part_count=2;}}
 int corrupt=(fusion&&strstr(argv[2],"bad"))||!strcmp(argv[2],"corrupt")||!strcmp(argv[2],"double-corrupt")||!strcmp(argv[2],"double-missing"),unknown=!strcmp(argv[2],"unknown"),hfs=!strcmp(argv[2],"hfs"),apfs=fusion||!strncmp(argv[2],"apfs",4),ntfs=!strcmp(argv[2],"ntfs"),raw=!strcmp(argv[2],"raw")||!strcmp(argv[2],"ndif")||hfs||apfs||ntfs||paired;
 if(!strcmp(argv[2],"apfs-udif"))raw=0;
 if(corrupt||unknown){assert(request(IMAGE_ATTACH,-1,&q)<0);clean();assert(request(IMAGE_VERIFY,-1,&q)<0);clean();close(input);puts("PASS manager: corrupt/unknown checksums never publish devices and all ownership rolled back");return 0;}
 if(part_count>1&&!paired&&!fusion){
  for(part_fault=1;part_fault<=7;part_fault++){assert(request(IMAGE_ATTACH,-1,&q)<0);clean();}part_fault=0;
  puts("PASS segmented manager: missing part, foreign set ID, reordered number, noncontiguous fork, bad payload CRC, fork overflow and duplicate descriptor refused with complete source rollback");
 }
 assert(request(IMAGE_VERIFY,-1,&q)==(raw?-2:0));clean();
 assert(!request(IMAGE_ATTACH,-1,&q));int id=q.disk;assert(id>=8&&image_source_native_busy(123));
 if(paired||fusion)assert(image_source_native_busy(124));
 Device*d=NULL;for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].id==id)d=devices+j;assert(d);
 ForeignIo volume={.context=d,.sectors=d->size/512,.logical_bytes=512,.read=io,.alloc=probe_alloc,.free=probe_free};ForeignEntry e;
 if(!strcmp(argv[2],"bulk")){
  /* Full filesystem path, including its repeated superblock/catalogue reads.
   * A single decoded window replays the compressed prefix on every read. */
  assert(!iso_volume_stat(&volume,"/bulk.bin",&e)&&e.size==4194304);
  u8 expected[65536],out[4096];char pattern_path[4096];snprintf(pattern_path,sizeof pattern_path,"%s",argv[1]);char*slash=strrchr(pattern_path,'/');assert(slash);strcpy(slash+1,"pattern.bin");
  int pf=open(pattern_path,O_RDONLY);assert(pf>=0&&read(pf,expected,sizeof expected)==sizeof expected);close(pf);
  backing_bytes=backing_calls=0;
  for(u64 at=0;at<e.size;at+=sizeof out){assert(iso_volume_read(&volume,"/bulk.bin",at,out,sizeof out)==sizeof out);assert(!memcmp(out,expected+(at%sizeof expected),sizeof out));}
  u64 forward=backing_bytes,calls=backing_calls;assert(forward<input_size*3+524288);
  /* Metadata hit and backwards data miss must both preserve exact content. */
  assert(iso_volume_read(&volume,"/bulk.bin",65536,out,sizeof out)==sizeof out&&!memcmp(out,expected,sizeof out));
  assert(iso_volume_read(&volume,"/bulk.bin",4190208,out,sizeof out)==sizeof out&&!memcmp(out,expected+61440,sizeof out));
  assert(!request(IMAGE_DETACH,id,&q));clean();close(input);
  printf("PASS bulk filesystem: 4MiB in 1024 positional reads, forward backing=%llu bytes/%llu calls, encoded file=%llu bytes, rewind/tail exact, ownership clean; not wall latency\n",(unsigned long long)forward,(unsigned long long)calls,(unsigned long long)input_size);return 0;
 }
 if(ntfs){
  ForeignFs*f=image_mem_alloc(sizeof *f);FvNode root,node;ImageProbe view={&caches->image,0,d->size/512};assert(f&&!fv_mount_alloc(f,&view,d->size,probe_bytes,probe_alloc,probe_free)&&!fv_root(f,&root));
  assert(!fv_lookup(f,&root,"streams.bin:notes",&node)&&node.size==6000);u8 out[6000];assert(fv_read(f,&node,0,out,sizeof out)==sizeof out);for(unsigned j=0;j<sizeof out;j++)assert(out[j]==(u8)(j*19+7));fv_release(f);image_mem_free(f);
 }else if(hfs||apfs){
  const char*path=apfs?"/Test APFS/café.txt":"/café.txt";u8 out[8192];
  assert(!(apfs?apfs_volume_stat:hfs_volume_stat)(&volume,path,&e)&&e.ro&&!e.dir&&e.size==70123);
  assert((apfs?apfs_volume_read:hfs_volume_read)(&volume,path,65533,out,9)==9);for(unsigned j=0;j<9;j++)assert(out[j]==(u8)((65533+j)*17+23));
  if(fusion){
   for(u64 at=0;at<70123;){size_t n=MIN((u64)sizeof out,70123-at);assert(apfs_volume_read(&volume,path,at,out,n)==(i64)n);for(size_t k=0;k<n;k++)assert(out[k]==(u8)((at+k)*17+23));at+=n;}
   assert(apfs_volume_read(&volume,"/Test APFS/hello.txt",0,out,19)==19&&!memcmp(out,"APPLE_VOLUME_PROOF\n",19));
   u64 marker=IMAGE8_FUSION_MARKER;assert(d->read(d->context,marker-512,out,512)<0);
   if(strstr(argv[1],"dirty")){memset(caches->cache_bytes,0,sizeof caches->cache_bytes);source_error=2;assert(apfs_volume_read(&volume,"/Test APFS/hello.txt",0,out,19)<0);source_error=0;memset(caches->cache_bytes,0,sizeof caches->cache_bytes);}
  }

 }else{assert(!iso_volume_stat(&volume,"/proof.txt",&e)&&e.ro&&!e.dir&&e.size==19);char out[32]={0};assert(iso_volume_read(&volume,"/proof.txt",0,out,sizeof out)==19&&!memcmp(out,"IMAGE8_ISO_CONTENT\n",19));}
 assert(request(IMAGE_VERIFY,id,&q)==(raw?-2:0));assert(!request(IMAGE_INFO,id,&q)&&!strcmp(q.path,request_path));assert(!request(IMAGE_NEXT,-1,&q)&&q.disk==id);assert(request(IMAGE_NEXT,id,&q)<0);
 busy=1;assert(request(IMAGE_DETACH,id,&q)<0&&image_source_native_busy(123));busy=0;detach_error=1;assert(request(IMAGE_DETACH,id,&q)<0&&image_source_native_busy(123));detach_error=0;
 assert(!request(IMAGE_DETACH,id,&q));clean();assert(request(IMAGE_DETACH,id,&q)<0);
 proc[1].fd[0]=(FD){.id=1,.backend=2,.inode=123,.write=1};assert(request(IMAGE_ATTACH,-1,&q)<0);memset(proc[1].fd,0,sizeof proc[1].fd);clean();
 source_error=1;assert(request(IMAGE_ATTACH,-1,&q)<0);source_error=0;clean();registry_error=1;assert(request(IMAGE_ATTACH,-1,&q)<0);registry_error=0;clean();
 if(paired||fusion){proc[1].fd[0]=(FD){.id=1,.backend=2,.inode=124,.write=1};assert(request(IMAGE_ATTACH,-1,&q)<0);memset(proc[1].fd,0,sizeof proc[1].fd);clean();part_fault=1;assert(request(IMAGE_ATTACH,-1,&q)<0);part_fault=0;clean();assert(!image_source_native_busy(124));}
 int reached=0;for(long available=0;available<256;available++){budget=available;int r=request(IMAGE_ATTACH,-1,&q);if(!r){id=q.disk;budget=-1;assert(!request(IMAGE_DETACH,id,&q));reached=1;clean();break;}clean();}budget=-1;assert(reached);
#ifndef IMAGE8_HOST_ASAN
 assert(stack_seen);
#endif
 close(input);puts("PASS manager/source integration: standalone verify, attach/filesystem navigation, IDs >7, source pin/writer refusal, busy/detach/I/O/registry/OOM rollback and complete cleanup; host platform boundaries only");
}
