/* Exercise the actual kernel-facing backend without privileged IRQ ops. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../fs/tmcbfs2_runtime.c"
u32 persistent,fsrev,usednodes,theme,wall,dock,reduce_motion,opaque,dark;
struct Boot boot;
static u8*disk;static unsigned long reads;static long budget=-1,owned;static int fail_read;
static int read_page(void*x,u64 b,void*p){(void)x;assert(b<4096);reads++;if(fail_read)return -1;memcpy(p,disk+b*T2_BLOCK,T2_BLOCK);return 0;}
static int write_page(void*x,u64 b,const void*p){(void)x;assert(b<4096);memcpy(disk+b*T2_BLOCK,p,T2_BLOCK);return 0;}
static int sync_page(void*x){(void)x;return 0;}
/* Track requested allocator payload, not libc overhead or guest heap use. */
typedef union {max_align_t align;size_t bytes;} AllocHeader;
static unsigned long alloc_calls;static size_t live_bytes,peak_bytes;
static void*allocate(void*x,size_t n){(void)x;if(!budget)return NULL;if(budget>0)budget--;AllocHeader*h=malloc(sizeof *h+n);if(!h)return NULL;h->bytes=n;owned++;alloc_calls++;live_bytes+=n;if(live_bytes>peak_bytes)peak_bytes=live_bytes;return h+1;}
static void deallocate(void*x,void*p){(void)x;if(p){AllocHeader*h=(AllocHeader*)p-1;assert(owned>0&&live_bytes>=h->bytes);owned--;live_bytes-=h->bytes;free(h);}}
int bootfs_lookup(const char*p){return !strncmp(p,"/System",7)?1200:-2;}
int bootfs_stat(int v,Dirent*d){if(v!=1200)return -1;*d=(Dirent){.id=1200,.size=6,.ro=1};return 0;}
int bootfs_list(int v,Dirent*d,int cap,int skip){(void)v;(void)d;(void)cap;(void)skip;return 0;}
int bootfs_open(Process*p,int id,int write){if(id!=1200||write)return -1;for(int j=0;j<12;j++)if(!p->fd[j].id){p->fd[j]=(FD){.id=id};return j;}return -1;}
int bootfs_read(FD*f,void*p,int count){if(f->id!=1200)return -1;int n=MIN((u64)count,6-f->at);memcpy(p,"SYSTEM"+f->at,n);f->at+=n;return n;}
static u64 node(u64 parent,const char*name,int kind){u64 id;assert(!tmc2_create(&fs,parent,name,kind,&id));return id;}
static void check_pages(const char*path,u64 snapshot){
 T2Entry parent;assert(!resolve(DOCS,&parent));static Dirent expected[128],actual[128];
 const int caps[]={0,1,37,64,128},skips[]={0,1,36,64,1088,1101,2048};
 for(unsigned a=0;a<COUNT(caps);a++)for(unsigned b=0;b<COUNT(skips);b++){
  int cap=caps[a],skip=skips[b],n=0,r=0;u64 cookie=0;T2Entry e;
  while(n<cap&&(r=snapshot?tmc2_view_readdir(&fs,snapshot,parent.key,&cookie,&e):tmc2_readdir(&fs,parent.key,&cookie,&e))==1){if(skip){skip--;continue;}entry(&e,expected+n);if(snapshot)expected[n].ro=1;n++;}assert(r>=0);
  assert(fs2_list(path,actual,cap,skips[b])==n&&!memcmp(expected,actual,n*sizeof *actual));
 }
 size_t base_bytes=live_bytes;long base_owned=owned;reads=alloc_calls=0;peak_bytes=base_bytes;
 int count=fs2_list(path,actual,64,1088);unsigned long fast=reads,fast_allocs=alloc_calls;size_t fast_peak=peak_bytes-base_bytes;assert(owned==base_owned&&live_bytes==base_bytes);
 reads=alloc_calls=0;peak_bytes=base_bytes;int skip=1088,n=0,r;u64 cookie=0;T2Entry e;
 while(n<64&&(r=snapshot?tmc2_view_readdir(&fs,snapshot,parent.key,&cookie,&e):tmc2_readdir(&fs,parent.key,&cookie,&e))==1){if(skip)skip--;else n++;}assert(count==n&&fast*10<reads&&owned==base_owned&&live_bytes==base_bytes);
 printf("PASS production pagination %s: late page %d exact entries, block reads legacy=%lu batched=%lu; no wall-time/TCG speed claim\n",snapshot?"snapshot":"live",count,reads,fast);
 printf("PASS host allocator requested-payload %s: calls legacy=%lu batched=%lu; peak-extra-bytes legacy=%zu batched=%zu; zero residual; excludes libc overhead/output array/guest heap\n",snapshot?"snapshot":"live",alloc_calls,fast_allocs,peak_bytes-base_bytes,fast_peak);
 assert(fs2_list(path,NULL,0,0)==0&&fs2_list(path,actual,-1,0)<0&&fs2_list(path,actual,1,-1)<0);
 long baseline=owned;Fs2Page page={actual,64,0,0,!!snapshot};Tmc2 copy=fs;fail_read=1;assert(tmc2_dir_visit(&copy,snapshot,parent.key,page_entry,&page)<0);fail_read=0;assert(owned==baseline);
 int reached=0;for(long k=0;k<64;k++){copy=fs;page.n=0;budget=k;int rc=tmc2_dir_visit(&copy,snapshot,parent.key,page_entry,&page);budget=-1;assert(owned==baseline);if(rc>=0){reached=1;break;}}assert(reached);
}
int main(void){
 disk=calloc(4096,T2_BLOCK);assert(disk);assert(!tmc2_format(&fs,(T2Io){0,4096,read_page,write_page,sync_page,allocate,deallocate}));fs2_active=1;
 u64 users=node(1,"Users",T2_DIR),home=node(users,"User",T2_DIR);node(home,"Documents",T2_DIR);u64 library=node(home,"Library",T2_DIR);node(library,"Preferences",T2_DIR);
 Process p={0};static u8 in[65536],out[65536];for(unsigned i=0;i<sizeof in;i++)in[i]=(i*19+23)%251;
 assert(!fs2_create(DOCS "/large",0));int fd=fs2_open(&p,DOCS "/large",1);assert(fd>=0&&p.fd[fd].backend==2);assert(fs2_write(&p,fd,in,sizeof in)==sizeof in);assert(!fs2_close(&p,fd));
 Dirent e;assert(!fs2_stat(DOCS "/large",&e)&&e.size==sizeof in);fd=fs2_open(&p,DOCS "/large",0);assert(fs2_read(&p,fd,out,sizeof out)==sizeof out&&!memcmp(in,out,sizeof in));assert(!fs2_close(&p,fd));
 for(unsigned i=0;i<1100;i++){char path[PATHLEN];snprintf(path,sizeof path,DOCS "/item-%04u",i);assert(!fs2_create(path,0));}
 /* Independent enumeration, not just direct lookup: readdir must retain the
  * directory ID while its result structure is overwritten at every entry. */
 static Dirent page[37];int total=0,got;u64 previous=0;
 while((got=fs2_list(DOCS,page,37,total))>0){for(int j=0;j<got;j++){assert(page[j].id>previous);previous=page[j].id;}total+=got;assert(total<=1102);}
 assert(got==0&&total==1101);assert(fs2_list(DOCS,page,37,total)==0);check_pages(DOCS,0);
 assert(!fs2_stat(DOCS "/item-1099",&e)&&e.id>1024);assert(tmc2_inode_count(&fs)>1100);fd=fs2_open(&p,DOCS "/item-1099",1);assert(fd>=0&&p.fd[fd].id==-1);assert(fs2_write(&p,fd,"INODE",5)==5);assert(!fs2_close(&p,fd));
 fd=fs2_open(&p,DOCS "/item-1099",0);assert(fs2_read(&p,fd,out,5)==5&&!memcmp(out,"INODE",5));assert(!fs2_close(&p,fd));
 fd=fs2_open(&p,"/System/proof",0);assert(fd>=0);assert(fs2_read(&p,fd,out,6)==6&&!memcmp(out,"SYSTEM",6));assert(!fs2_close(&p,fd));
 assert(!fs2_snap_create("before"));T2Entry page_snapshot;assert(!tmc2_snapshot_find(&fs,"before",&page_snapshot));check_pages("/.snapshots/before/Users/User/Documents",page_snapshot.key);fd=fs2_open(&p,DOCS "/large",1);assert(fs2_write(&p,fd,"short",5)==5);assert(!fs2_close(&p,fd));assert(!fs2_stat(DOCS "/large",&e)&&e.size==5);
 /* View reads must use the snapshot root, not live inode contents or bootfs. */
 const char*view="/.snapshots/before/Users/User/Documents/large";
 assert(!fs2_stat(view,&e)&&e.ro&&e.size==sizeof in);int frozen=fs2_open(&p,view,0);assert(frozen>=0&&p.fd[frozen].backend==3);
 assert(fs2_read(&p,frozen,out,sizeof out)==sizeof out&&!memcmp(in,out,sizeof in));assert(!fs2_seek(&p,frozen,32768));assert(fs2_read(&p,frozen,out,512)==512&&!memcmp(in+32768,out,512));assert(!fs2_close(&p,frozen));
 assert(fs2_open(&p,view,1)<0&&fs2_create("/.snapshots/before/injected",0)<0&&fs2_remove(view,0)==-REMOVE_READ_ONLY&&fs2_move(view,DOCS "/stolen")<0);
 assert(fs2_stat("/.snapshots/before/System/proof",&e)<0);assert(fs2_list("/.snapshots/before/Users/User/Documents",page,37,1090)==11);for(int j=0;j<11;j++)assert(page[j].ro);
 assert(!fs2_snap_verify("before"));assert(!fs2_snap_restore("before"));assert(!fs2_stat(DOCS "/large",&e)&&e.size==sizeof in);
 assert(!fs2_move(DOCS "/item-1099",DOCS "/renamed"));assert(!fs2_stat(DOCS "/renamed",&e)&&e.id>1024);assert(fs2_stat(DOCS "/item-1099",&e)<0);
 fd=fs2_open(&p,DOCS "/large",0);assert(!fs2_seek(&p,fd,1ull<<34));assert(!fs2_read(&p,fd,out,64));assert(!fs2_close(&p,fd));
 memset(in,0x93,512);assert(!fs2_account(0,in,1));assert(!fs2_account(0,out,0)&&!memcmp(in,out,512));
 FsInfo info;assert(!fs2_info(&info)&&info.total==4096ull*T2_BLOCK&&info.snaps==1);assert(fs2_remove(DOCS,0)==-REMOVE_NOT_EMPTY);
 T2Entry parent;assert(!resolve(HOME "/Library/Preferences",&parent));node(parent.key,"com.tinymacos.appearance.plist",T2_FILE);assert(fs2_remove(HOME "/Library",REMOVE_RECURSIVE)==-REMOVE_READ_ONLY);assert(!fs2_stat(HOME "/Library/Preferences/com.tinymacos.appearance.plist",&e));
 /* More than 16 snapshots through both the paged ABI and browsable catalogue. */
 for(int j=0;j<24;j++){char name[28];snprintf(name,sizeof name,"many-%02d",j);assert(!fs2_snap_create(name));}
 SnapInfo snaps[7];int count=0;while((got=fs2_snap_page(snaps,7,count))>0)count+=got;assert(got==0&&count==25);assert(fs2_list("/.snapshots",page,37,0)==25);
 assert(fs2_local_backup(0)==0&&!fs2_local_backup(1)&&fs2_local_backup(0)==1);T2Entry checkpoint;assert(!tmc2_snapshot_find(&fs,"Copia locale",&checkpoint));u64 old_checkpoint=checkpoint.key;
 assert(!fs2_local_backup(1)&&!tmc2_snapshot_find(&fs,"Copia locale",&checkpoint)&&checkpoint.key!=old_checkpoint);assert(tmc2_view_stat(&fs,old_checkpoint,1,&checkpoint)<0);
 frozen=fs2_open(&p,view,0);assert(frozen>=0);
 assert(!fs2_remove(DOCS "/renamed",0));assert(!fs2_snap_delete("before"));assert(fs2_read(&p,frozen,out,1)<0);assert(!fs2_close(&p,frozen));assert(fs2_open(&p,"/System/proof",1)<0);
 /* The shared listing API never suppresses dot-prefixed installed/user names. */
 assert(!fs2_create(DOCS "/.build-visible",0));int found_dot=0,skip=0;while((got=fs2_list(DOCS,page,37,skip))>0){for(int j=0;j<got;j++)if(!strcmp(page[j].name,".build-visible"))found_dot++;skip+=got;}assert(got==0&&found_dot==1);
 /* Native disk format stays 48 bytes; long paths do not imply recursive
  * stack growth. Exercise 200 actual directory levels (> old PATHLEN). */
 char deep[PATHLEN]=DOCS "/deep";assert(!fs2_create(deep,1));
 for(int level=0;level<200;level++){append(deep,"/d",PATHLEN);assert(!fs2_create(deep,1));}
 append(deep,"/leaf",PATHLEN);assert(!fs2_create(deep,0));assert(!fs2_stat(deep,&e));
 assert(fs2_remove(DOCS "/deep",0)==-REMOVE_NOT_EMPTY);assert(!fs2_stat(deep,&e));
 assert(!fs2_remove(DOCS "/deep",REMOVE_RECURSIVE)&&fs2_stat(deep,&e)<0);
 puts("PASS native wide path and heap DFS: 200 directory levels, no recursive stack growth, validation/nonempty refusal then full removal");
 node(1,"System",T2_DIR);Dirent roots[8];int nr=fs2_list("/",roots,8,0);assert(nr==2&&!strcmp(roots[0].name,".snapshots")&&!strcmp(roots[1].name,"Users"));assert(fs2_list("/",roots,1,1)==1&&!strcmp(roots[0].name,"Users"));assert(!fs2_list("/",roots,8,2));
 tmc2_close(&fs);assert(!owned);free(disk);
 puts("PASS actual FS2 kernel backend: 64KiB file, 1100 files/inode IDs beyond bootfs 1024, separate bootfs handles, 64-bit seek, overwrite truncation, rename, CoW snapshot restore/delete, private account slots, paged snapshot catalogue, read-only snapshot namespace/FD isolation, atomic local checkpoints and volume capacity");return 0;
}
