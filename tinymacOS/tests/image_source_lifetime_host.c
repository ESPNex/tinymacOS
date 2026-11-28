/* Real FS2 runtime + image manager/source lifetime integration. Platform,
 * IRQ lock and block registry are host doubles, not guest concurrency proof. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../kernel/k.h"
static void host_lock(RecSpin*s,u32*f){*f=s->depth?0:0x200;s->depth++;}
static void host_unlock(RecSpin*s,u32 f){(void)f;assert(s->depth>0);s->depth--;}
#define rec_lock host_lock
#define rec_unlock host_unlock
#define fs2_read fs2_read_native
#include "../fs/tmcbfs2_runtime.c"
#undef fs2_read
int fs2_read(Process*,int,void*,int);
#include "../fs/image_source.c"
#include "../fs/images.c"
Process proc[NPROC];RecSpin fs_gate;
u32 persistent,fsrev,usednodes,theme,wall,dock,reduce_motion,opaque,dark;struct Boot boot;
static u8*disk;static long owned,budget=-1;static unsigned stack_seen;
void*image_mem_alloc(size_t n){if(!budget)return NULL;if(budget>0)budget--;void*p=calloc(1,n);if(p)owned++;return p;}
void image_mem_free(void*p){if(p){assert(owned>0);owned--;free(p);}}
u64 page_get(void){return (u64)image_mem_alloc(4096);}void page_put(u64 p){image_mem_free((void*)p);}
void retail_stop(void){abort();}
static int read_page(void*x,u64 b,void*p){(void)x;assert(b<4096);memcpy(p,disk+b*T2_BLOCK,T2_BLOCK);return 0;}
static int write_page(void*x,u64 b,const void*p){(void)x;assert(b<4096);memcpy(disk+b*T2_BLOCK,p,T2_BLOCK);return 0;}
static int sync_page(void*x){(void)x;return 0;}
static void*allocate(void*x,size_t n){(void)x;return calloc(1,n);}static void deallocate(void*x,void*p){(void)x;free(p);}
int bootfs_lookup(const char*p){(void)p;return -2;}
int bootfs_stat(int v,Dirent*d){(void)v;(void)d;return -1;}
int bootfs_list(int v,Dirent*d,int cap,int skip){(void)v;(void)d;(void)cap;(void)skip;return -1;}
int bootfs_open(Process*p,int id,int write){(void)p;(void)id;(void)write;return -1;}
int bootfs_read(FD*f,void*p,int count){(void)f;(void)p;(void)count;return -1;}
int fs_stat(const char*p,Dirent*d){return fs2_stat(p,d);}int fs_open(Process*p,const char*path,int w){return fs2_open(p,path,w);}int fs_close(Process*p,int f){return fs2_close(p,f);}
int fs2_read(Process*p,int fd,void*out,int n){
#ifndef IMAGE8_HOST_ASAN
 char marker;for(ImageSource*s=sources;s;s=s->next)if(s->reader==p){assert((u8*)&marker>=(u8*)s->stack&&(u8*)&marker<(u8*)s->stack+SOURCE_STACK_BYTES);stack_seen++;}
#endif
 return fs2_read_native(p,fd,out,n);
}
#ifdef IMAGE8_HOST_ASAN
i64 image_source_stack_call(void*stack,i64(*fn)(void*),void*arg){(void)stack;return fn(arg);}
#endif
int vol_source_open(const char*p,const Process*q,int n,ForeignIo*i,char path[PATHLEN],int*t,int*d){(void)p;(void)q;(void)n;(void)i;(void)path;(void)t;(void)d;return -1;}
void vol_source_close(ForeignIo*i){(void)i;abort();}void vol_refresh(void){}
int vol_disk_busy(int d,const Process*p,int n){(void)d;(void)p;(void)n;return 0;}
typedef struct{int id;void*context;u64 size;int(*read)(void*,u64,void*,size_t);} Device;
static Device devices[8];static int serial_id=8;
int block_image_add(void*x,u64 z,int(*r)(void*,u64,void*,size_t)){for(unsigned j=0;j<COUNT(devices);j++)if(!devices[j].context){devices[j]=(Device){serial_id++,x,z,r};return devices[j].id;}return -1;}
int block_image_remove(int id){for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].context&&devices[j].id==id){memset(devices+j,0,sizeof(Device));return 0;}return -1;}
static int manage(int op,int id,const char*path){ImageRequest q={.operation=op,.disk=id};if(path)strset(q.path,path,PATHLEN);int r=fs_image_manage(proc+1,&q);assert(!fs_gate.depth);return r?r:q.disk;}
static void detach(int id){assert(manage(IMAGE_DETACH,id,NULL)==id);}
static void clean(void){assert(!owned&&!sources&&!caches&&!probing);for(unsigned j=0;j<COUNT(devices);j++)assert(!devices[j].context);}
static int io(void*x,u64 l,u32 n,void*out){Device*d=x;return d->read(d->context,l*512,out,n*512);}
static void content(int id,const u8*pattern){
 Device*d=NULL;for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].context&&devices[j].id==id)d=devices+j;assert(d);
 ForeignIo volume={.context=d,.sectors=d->size/512,.logical_bytes=512,.read=io,.alloc=probe_alloc,.free=probe_free};ForeignEntry e;u8 out[4096];
 assert(!iso_volume_stat(&volume,"/bulk.bin",&e)&&e.size==4194304);
 for(u64 at=0;at<e.size;at+=sizeof out){assert(iso_volume_read(&volume,"/bulk.bin",at,out,sizeof out)==sizeof out);assert(!memcmp(out,pattern+at%65536,sizeof out));}
}
static u64 node(u64 parent,const char*name,int kind){u64 id;assert(!tmc2_create(&fs,parent,name,kind,&id));return id;}
int main(int argc,char**argv){
 assert(argc==4);FILE*in=fopen(argv[1],"rb"),*pat=fopen(argv[2],"rb");assert(in&&pat);u8 pattern[65536],data[65536];assert(fread(pattern,1,sizeof pattern,pat)==sizeof pattern);fclose(pat);
 disk=calloc(4096,T2_BLOCK);assert(disk);assert(!tmc2_format(&fs,(T2Io){0,4096,read_page,write_page,sync_page,allocate,deallocate}));fs2_active=1;
 u64 users=node(1,"Users",T2_DIR),home=node(users,"User",T2_DIR);node(home,"Documents",T2_DIR);
 const char*live=DOCS "/held.dmg",*snap="/.snapshots/held/Users/User/Documents/held.dmg",*local="/.snapshots/Copia locale/Users/User/Documents/held.dmg";
 Process*p=proc+1;assert(!fs2_create(live,0));int writer=fs2_open(p,live,1);assert(writer>=0);size_t n;while((n=fread(data,1,sizeof data,in)))assert(fs2_write(p,writer,data,n)==(int)n);assert(!ferror(in));fclose(in);
 Dirent e;assert(!fs2_stat(live,&e));u64 inode=e.id;
 assert(manage(IMAGE_ATTACH,-1,live)<0);clean();assert(!fs2_close(p,writer));
 int native=manage(IMAGE_ATTACH,-1,live);assert(native>=8&&image_native_busy(inode));content(native,pattern);
 assert(fs2_open(p,live,1)<0&&fs2_remove(live,0)<0);
 /* Rename preserves inode identity: it need not freeze the whole native
  * namespace, but no path alias may bypass the inode's write/remove pin. */
 assert(!fs2_move(live,DOCS "/moved.dmg"));assert(fs2_open(p,DOCS "/moved.dmg",1)<0&&fs2_remove(DOCS "/moved.dmg",0)<0);content(native,pattern);assert(!fs2_move(DOCS "/moved.dmg",live));
 assert(fs2_remove(DOCS,REMOVE_RECURSIVE)<0);assert(!fs2_snap_create("held"));assert(fs2_snap_restore("held")<0);
 T2Entry se;assert(!tmc2_snapshot_find(&fs,"held",&se));u64 held=se.key;
 int frozen=manage(IMAGE_ATTACH,-1,snap);assert(frozen>=8&&image_source_snapshot_busy(held));
 assert(fs2_snap_delete("held")<0);detach(native);assert(!image_native_busy(inode)&&!image_native_attached());
 /* A snapshot source must remain the old file after LIVE mutation/deletion
  * and unrelated snapshot deletion (which runs the real collector). */
 writer=fs2_open(p,live,1);assert(writer>=0&&fs2_write(p,writer,"changed",7)==7&&!fs2_close(p,writer));assert(!fs2_remove(live,0));
 assert(!fs2_snap_create("unrelated")&&!fs2_snap_delete("unrelated"));content(frozen,pattern);assert(!fs2_snap_restore("held"));content(frozen,pattern);
 detach(frozen);assert(!image_source_snapshot_busy(held));clean();assert(!fs2_snap_delete("held"));
 /* Atomic local-checkpoint replacement must not retire a mounted image's
  * source snapshot. After detach replacement must work and free the old root. */
 assert(!fs2_local_backup(1));assert(!tmc2_snapshot_find(&fs,"Copia locale",&se));u64 old=se.key;
 frozen=manage(IMAGE_ATTACH,-1,local);assert(frozen>=8&&image_source_snapshot_busy(old));assert(fs2_local_backup(1)<0&&fs2_snap_delete("Copia locale")<0);content(frozen,pattern);
 detach(frozen);clean();assert(!fs2_local_backup(1)&&!tmc2_snapshot_find(&fs,"Copia locale",&se)&&se.key!=old);
 /* Source/manager allocation failures must not retain native/snapshot pins. */
 for(int which=0;which<2;which++){
  const char*path=which?local:live;int reached=0;
  for(long allowed=0;allowed<96;allowed++){budget=allowed;int id=manage(IMAGE_ATTACH,-1,path);budget=-1;if(id>=0){detach(id);reached=1;}clean();assert(!image_native_busy(inode)&&!image_source_snapshot_busy(se.key));if(reached)break;}assert(reached);
 }
 /* Real two-inode AppleDouble lifetime: both files stay protected, not just
  * the metadata sidecar used as the public attach path. */
 const char*pair[2]={DOCS "/._double.img",DOCS "/double.img"};u64 pair_id[2];
 for(int k=0;k<2;k++){char fixture[4096];snprintf(fixture,sizeof fixture,"%s/%s",argv[3],k?"double-raw-v2.img":"._double-raw-v2.img");FILE*f=fopen(fixture,"rb");assert(f&&!fs2_create(pair[k],0));int fd=fs2_open(p,pair[k],1);assert(fd>=0);while((n=fread(data,1,sizeof data,f)))assert(fs2_write(p,fd,data,n)==(int)n);assert(!ferror(f));fclose(f);assert(!fs2_close(p,fd));assert(!fs2_stat(pair[k],&e));pair_id[k]=e.id;}
 writer=fs2_open(p,pair[1],1);assert(writer>=0&&manage(IMAGE_ATTACH,-1,pair[0])<0);clean();assert(!fs2_close(p,writer));
 int paired=manage(IMAGE_ATTACH,-1,pair[0]);assert(paired>=8);
 for(int k=0;k<2;k++){assert(image_native_busy(pair_id[k]));assert(fs2_open(p,pair[k],1)<0&&fs2_remove(pair[k],0)<0);}
 assert(!fs2_move(pair[1],DOCS "/renamed-data.img"));assert(fs2_open(p,DOCS "/renamed-data.img",1)<0);
 Device*d=NULL;for(unsigned j=0;j<COUNT(devices);j++)if(devices[j].context&&devices[j].id==paired)d=devices+j;assert(d);ForeignIo view={.context=d,.sectors=d->size/512,.logical_bytes=512,.read=io,.alloc=probe_alloc,.free=probe_free};char proof[32]={0};assert(iso_volume_read(&view,"/proof.txt",0,proof,sizeof proof)==19&&!memcmp(proof,"IMAGE8_ISO_CONTENT\n",19));
 detach(paired);clean();assert(!fs2_move(DOCS "/renamed-data.img",pair[1]));
 int reached=0;for(long allowed=0;allowed<128;allowed++){budget=allowed;paired=manage(IMAGE_ATTACH,-1,pair[0]);budget=-1;if(paired>=0){detach(paired);reached=1;}clean();for(int k=0;k<2;k++)assert(!image_native_busy(pair_id[k]));if(reached)break;}assert(reached);
 for(int k=0;k<2;k++)assert(!fs2_remove(pair[k],0));puts("PASS real FS2 AppleDouble: both inodes pinned, data writer refuses attach, remove/write refused, renamed companion still reads exact ISO file, OOM releases both, detach permits removal");
#ifndef IMAGE8_HOST_ASAN
 assert(stack_seen);
#endif
 tmc2_close(&fs);free(disk);puts("PASS real FS2 + manager/source lifetime: native writer refusal and pin, recursive removal/restore blocked, snapshot identity survives live overwrite/delete/collector/restore, local-checkpoint replacement pinned until detach, allocation rollback and full cleanup; not IRQ/concurrency or external-source proof");return 0;
}
