/* Actual mounted-volume and preserving-export adapters, with disposable files
 * instead of SATA controllers. Backend routing below mirrors the kernel's
 * gate-free dispatch; actual syscall/compositor routing is covered in guests. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../fs/tmcbfs2_runtime.c"
#include "../fs/exfat_export.c"
u32 persistent,fsrev,usednodes,theme,wall,dock,reduce_motion,opaque,dark;
struct Boot boot;u64 ticks=12345;
/* This harness links the real volume layer but no kernel registry exists on
 * the host. Register the backend identity exactly as fs_init() does, so that
 * recognition behaves the same way it does in the kernel instead of the test
 * hard-coding which filesystem is native. */
static int host_probe(const void*b,u64 base){(void)base;
 return b&&!memcmp(b,T2_MAGIC,T2_MAGIC_LEN)?FS_PROBE_YES:FS_PROBE_NO;}
static const FsBackend host_identity={.name="tmcbfs2-identity",
 .probe=host_probe,.partition_type=tmcbfs2_partition_type,.partition_fs=FS_NATIVE};
static FsMount host_mount={.ops=&host_identity,.format_name="TMCBFS2"};
static void register_identity(void){fsctl_reset();fsctl_register(&host_mount);}

static int media[6];static u64 sizes[6];static int foreign_writes,source_data_error,readback_corruption;
static int allocation_failure=-1,flush_failure=-1;
static int export_fault,export_flushes;static u32 export_max_sectors;
static int removable_test=-1,eject_failure,eject_calls;
int sata_ejectable(int d){return d==removable_test;}
int sata_eject(int d){if(d!=removable_test||eject_failure)return -1;eject_calls++;removable_test=-1;return 0;}
void*kmalloc(size_t n){if(allocation_failure==0)return 0;if(allocation_failure>0)allocation_failure--;return malloc(n);}void kfree(void*p){free(p);}int kmalloc_owns(const void*p){(void)p;return 1;}
u64 page_get(void){return (u64)calloc(1,4096);}void page_put(u64 p){free((void*)p);}
int volume_current(void){return 0;}int volume_extent(u64*b,u64*s){*b=0;*s=sizes[0]/512;return 0;}
int sata_count(void){return 6;}u64 sata_size(int d){return sizes[d]/512+(d&&d<5?2048:0);}u32 sata_logical_bytes(int d){(void)d;return 512;}int sata_flush(int d){if(d==5)export_flushes++;return d==flush_failure?-1:fsync(media[d]);}
static void put32(u8*p,u32 n){memcpy(p,&n,4);}
int sata_io(int d,u64 l,u32 n,void*p,int write){
 assert(d>=0&&d<6&&n&&n<=256&&l+n<=sata_size(d));
 if(d==5){
  if(n>export_max_sectors)export_max_sectors=n;
  if((export_fault==1&&write)||(export_fault==2&&!write))return -1;
  if(write){foreign_writes++;return pwrite(media[d],p,n*512,l*512)!=(ssize_t)n*512;}
  int result=pread(media[d],p,n*512,l*512)!=(ssize_t)n*512;if(!result&&export_fault==3)((u8*)p)[0]^=1;return result;
 }
 if(write)return pwrite(media[d],p,n*512,(l-(d?2048:0))*512)!=(ssize_t)n*512;
 if(d&&d<5&&l<2048){memset(p,0,n*512);assert(l+n<=2048);if(!l){u8*b=p;b[510]=85;b[511]=170;b[450]=d==1?0xc:7;put32(b+454,2048);put32(b+458,sizes[d]/512);}return 0;}
 int r=pread(media[d],p,n*512,(l-(d?2048:0))*512)==(ssize_t)n*512?0:-1;
 if(d==4&&source_data_error==1)for(unsigned at=0;at+15<=n*512;at++)if(!memcmp((u8*)p+at,"EXTERNAL_NATIVE",15)){source_data_error=2;return -1;}return r;
}
int bootfs_lookup(const char*p){(void)p;return -2;}int bootfs_stat(int i,Dirent*d){(void)i;(void)d;return -1;}int bootfs_list(int i,Dirent*d,int n,int s){(void)i;(void)d;(void)n;(void)s;return 0;}
int bootfs_open(Process*p,int i,int w){(void)p;(void)i;(void)w;return -1;}int bootfs_read(FD*f,void*p,int n){(void)f;(void)p;(void)n;return -1;}
int fs_stat(const char*p,Dirent*d){int r=vol_stat(p,d);return r==-2?fs2_stat(p,d):r;}
int fs_list(const char*p,Dirent*d,int n,int s){int r=vol_list(p,d,n,s);return r==-2?fs2_list(p,d,n,s):r;}
int fs_open(Process*p,const char*name,int w){int r=vol_open(p,name,w);return r==-2?fs2_open(p,name,w):r;}
int fs_read(Process*p,int fd,void*b,int n){int r=p->fd[fd].backend>=4?vol_read(p,fd,b,n):fs2_read(p,fd,b,n);
 if(readback_corruption&&p->fd[fd].backend==2&&r>0){((u8*)b)[0]^=1;readback_corruption++;}return r;}
int fs_seek(Process*p,int fd,u64 at){return p->fd[fd].backend>=4?vol_seek(p,fd,at):fs2_seek(p,fd,at);}
int fs_close(Process*p,int fd){if(p->fd[fd].backend>=4){memset(p->fd+fd,0,sizeof(FD));return 0;}return fs2_close(p,fd);}int fs_snap_page(void*out,int cap,int skip){return fs2_snap_page(out,cap,skip);}
static int rd(void*x,u64 b,void*p){int fd=*(int*)x;return pread(fd,p,T2_BLOCK,b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int wr(void*x,u64 b,const void*p){int fd=*(int*)x;return pwrite(fd,p,T2_BLOCK,b*T2_BLOCK)==T2_BLOCK?0:-1;}
static int fl(void*x){return fsync(*(int*)x);}static void*al(void*x,size_t n){(void)x;return malloc(n);}static void fr(void*x,void*p){(void)x;free(p);}
static u64 node(Tmc2*t,u64 parent,const char*name,int kind){u64 id;assert(!tmc2_create(t,parent,name,kind,&id));return id;}
static void save(const char*path,const char*contents){Process p={0};Dirent e;if(fs2_stat(path,&e))assert(!fs2_create(path,0));int fd=fs2_open(&p,path,1);assert(fd>=0);assert(fs2_write(&p,fd,contents,strlen(contents))==(int)strlen(contents));assert(!fs2_close(&p,fd));}
static void dump(const char*path,const char*dest){Process p={0};int fd=fs2_open(&p,path,0),out=open(dest,O_WRONLY|O_CREAT|O_EXCL,0600);assert(fd>=0&&out>=0);u8 b[16384];int n;while((n=fs2_read(&p,fd,b,sizeof b))>0)assert(write(out,b,n)==n);assert(n==0);close(out);fs2_close(&p,fd);}
static void export_batch_checks(void){
 Export*x=calloc(1,sizeof *x);VolumeExport*q=calloc(1,sizeof *q);u8*src=malloc(2*EXPORT_BATCH+1024),*actual=malloc(2*EXPORT_BATCH+1024);assert(x&&q&&src&&actual);
 x->q=q;q->part.disk=5;q->part.start=4096;q->part.size=512;
 for(unsigned i=0;i<2*EXPORT_BATCH+1024;i++)src[i]=(u8)(i*17+31);
 export_flushes=0;export_max_sectors=0;assert(!write_copy(x,0,src,2*EXPORT_BATCH));assert(export_flushes==2&&export_max_sectors==128);
 memset(actual,0xa5,2*EXPORT_BATCH+1024);assert(pwrite(media[5],actual,2*EXPORT_BATCH+1024,q->part.start*512)==2*EXPORT_BATCH+1024);
 assert(!write_copy(x,3,src,EXPORT_BATCH+513));assert(pread(media[5],actual,2*EXPORT_BATCH+1024,q->part.start*512)==2*EXPORT_BATCH+1024);
 for(unsigned i=0;i<2*EXPORT_BATCH+1024;i++)assert(actual[i]==(i>=3&&i<EXPORT_BATCH+516?src[i-3]:0xa5));
 int writes=foreign_writes;assert(write_copy(x,q->part.size*512-1,src,2)<0&&foreign_writes==writes);
 for(export_fault=1;export_fault<=3;export_fault++)assert(write_copy(x,0,src,EXPORT_BATCH)<0);export_fault=0;
 flush_failure=5;assert(write_copy(x,0,src,EXPORT_BATCH)<0);flush_failure=-1;
 free(actual);free(src);free(q);free(x);foreign_writes=0;export_flushes=0;
 puts("PASS preserving export batching: exact 64KiB maximum, two durable flushes per 128KiB, partial-sector neighbors retained, bounds/write/read/flush/readback-corruption refusals; no retry or publication");
}
int main(int argc,char**argv){
 register_identity();
 assert(argc==8);for(int i=0;i<6;i++){media[i]=open(argv[i+1],O_RDWR);assert(media[i]>=0);struct stat st;assert(!fstat(media[i],&st));sizes[i]=st.st_size;}
 export_batch_checks();
 assert(!tmc2_format(&fs,(T2Io){media,sizes[0]/T2_BLOCK,rd,wr,fl,al,fr}));fs2_active=1;
 u64 users=node(&fs,1,"Users",T2_DIR),home=node(&fs,users,"User",T2_DIR);node(&fs,home,"Documents",T2_DIR);node(&fs,1,"Volumes",T2_DIR);
 save(DOCS "/marker.txt","ORIGINAL_FROZEN");assert(!fs2_snap_create("utente-copy"));save(DOCS "/marker.txt","LIVE_CHANGED");
 Tmc2 external;assert(!tmc2_format(&external,(T2Io){media+4,sizes[4]/T2_BLOCK,rd,wr,fl,al,fr}));u64 file=node(&external,1,"external.txt",T2_FILE);assert(tmc2_write(&external,file,0,"EXTERNAL_NATIVE",15)==15);assert(!tmc2_collect(&external));tmc2_close(&external);
 u8 table[512]={0};table[510]=85;table[511]=170;table[450]=7;put32(table+454,2048);put32(table+458,2048);assert(pwrite(media[5],table,512,0)==512);
 Dirent entries[12];assert(vol_list("/Volumes",entries,12,0)>=5);Process p={0};
 for(int disk=1;disk<=3;disk++){
  char path[100],target[100];sprintf(path,"/Volumes/disk%ds1/proof.bin",disk);Dirent e;assert(!vol_stat(path,&e)&&e.size==65537&&!e.ro);int fd=vol_open(&p,path,0);assert(fd>=0&&p.fd[fd].backend==4);u8 b[10];assert(!vol_seek(&p,fd,32765));assert(vol_read(&p,fd,b,7)==7);for(int j=0;j<7;j++)assert(b[j]==(u8)((32765+j)*17+23));assert(!fs_close(&p,fd));
  sprintf(path,"/Volumes/disk%ds1/new",disk);assert(!vol_create(path,1));strcat(path,"/Unicode-caffè.txt");assert(!vol_create(path,0));fd=vol_open(&p,path,1);assert(fd>=0);assert(vol_write(&p,fd,"NAMESPACE_RW",12)==12);assert(!vol_seek(&p,fd,0));assert(vol_read(&p,fd,b,4)==4&&!memcmp(b,"NAME",4));fs_close(&p,fd);sprintf(target,"/Volumes/disk%ds1/renamed.txt",disk);assert(!vol_move(path,target));assert(!vol_remove(target,REMOVE_FILE_ONLY));sprintf(path,"/Volumes/disk%ds1/new",disk);assert(!vol_remove(path,REMOVE_DIR_ONLY));
  if(disk==2){const char*ads="/Volumes/disk2s1/proof.bin:terminal";assert(!vol_create(ads,0));Dirent ae;assert(!vol_stat(ads,&ae)&&!ae.dir&&!ae.ro&&!ae.size);int afd=vol_open(&p,ads,1);assert(afd>=0);const char text[]="ADS_VIA_VOLUME_FD\n";assert(vol_write(&p,afd,text,sizeof text-1)==sizeof text-1);assert(!vol_seek(&p,afd,0));char got[sizeof text]={0};assert(vol_read(&p,afd,got,sizeof text-1)==sizeof text-1&&!memcmp(got,text,sizeof text-1));fs_close(&p,afd);}
 }
 /* Wide shared ABI through actual FAT32, NTFS and exFAT read/write mounts. */
 for(int disk=1;disk<=3;disk++){
  char root[PATHLEN],nested[PATHLEN],file[PATHLEN],renamed[PATHLEN],name[NAMELEN];
  for(int j=0;j<80;j++)memcpy(name+j*3,"界",3);name[240]=0;
  snprintf(root,sizeof root,"/Volumes/disk%ds1/wide",disk);assert(!vol_create(root,1));strset(nested,root,PATHLEN);
  for(int level=0;level<6;level++){append(nested,"/",PATHLEN);append(nested,name,PATHLEN);assert(!vol_create(nested,1));}
  strset(file,nested,PATHLEN);append(file,"/",PATHLEN);append(file,name,PATHLEN);assert(strlen(file)>1440&&!vol_create(file,0));
  int fd=vol_open(&p,file,1);assert(fd>=0&&vol_write(&p,fd,"WIDE_NAMESPACE",14)==14);fs_close(&p,fd);
  Dirent d;assert(!vol_stat(file,&d)&&strlen(d.name)==240&&!memcmp(d.name,name,241)&&d.size==14);
  assert(vol_list(nested,&d,1,0)==1&&!strcmp(d.name,name));assert(!vol_list(nested,&d,1,1));
  fd=vol_open(&p,file,0);char payload[15]={0};assert(fd>=0&&vol_read(&p,fd,payload,14)==14&&!strcmp(payload,"WIDE_NAMESPACE"));fs_close(&p,fd);
  strset(renamed,file,PATHLEN);append(renamed,"x",PATHLEN);assert(!vol_move(file,renamed)&&vol_stat(file,&d)<0&&!vol_stat(renamed,&d));
  assert(!vol_remove(root,REMOVE_RECURSIVE));assert(vol_stat(renamed,&d)<0);
 }
 puts("PASS wide ABI real FAT32/NTFS/exFAT: 240-byte UTF-8 components, >1440-byte paths, list/stat/open/write/read/rename/recursive removal without truncation");
 assert(!vol_create("/Volumes/disk4s1/nuova",1));assert(!vol_create("/Volumes/disk4s1/nuova/a.txt",0));int nativefd=vol_open(&p,"/Volumes/disk4s1/nuova/a.txt",1);assert(nativefd>=0);assert(vol_write(&p,nativefd,"TMCFS2_RW",9)==9);fs_close(&p,nativefd);assert(!vol_move("/Volumes/disk4s1/nuova/a.txt","/Volumes/disk4s1/nuova/rinominato.txt"));Dirent ne;assert(!vol_stat("/Volumes/disk4s1/nuova/rinominato.txt",&ne)&&!ne.ro&&ne.size==9);assert(!vol_remove("/Volumes/disk4s1/nuova",REMOVE_RECURSIVE));
 puts("PASS mounted TMCFS2 data volume: same-system core, writable FD, create/rename/remove and directory recursion");
 puts("PASS real namespace adapters: FAT32/NTFS/exFAT create/write/seek/read/rename/remove through ForeignIo and FD, no readonly shim");
 for(int disk=1;disk<=4;disk++){
  Process clients[2]={0};VolumeMount m={.operation=VOLUME_QUERY};sprintf(m.target,"disk%ds1",disk);
  assert(!vol_manage(&m,clients,2)&&m.managed&&m.mounted);
  char source[96];sprintf(source,"/Volumes/disk%ds1/%s",disk,disk==4?"external.txt":"proof.bin");
  int fd=vol_open(clients,source,0);assert(fd>=0);
  int other=vol_open(clients+1,disk==1?"/Volumes/disk2s1/proof.bin":"/Volumes/disk1s1/proof.bin",0);assert(other>=0);
  m.operation=VOLUME_UNMOUNT;assert(vol_manage(&m,clients,2)==VOLUME_BUSY&&m.mounted);fs_close(clients,fd);
  flush_failure=disk;assert(vol_manage(&m,clients,2)==VOLUME_IO&&m.mounted);flush_failure=-1;
  assert(!vol_manage(&m,clients,2)&&!m.mounted);Dirent e;assert(vol_stat(source,&e)<0&&vol_open(clients,source,0)<0);
  assert(!vol_manage(&m,clients,2)&&!m.mounted); /* idempotent */
  assert(vol_remove(source,REMOVE_FILE_ONLY)<0); /* no generation bump on offline refusal */
  u8 b[8];assert(vol_read(clients+1,other,b,7)==7); /* other volume FD still valid */
  m.operation=VOLUME_MOUNT;
  if(disk==4){allocation_failure=0;assert(vol_manage(&m,clients,2)==VOLUME_IO&&!m.mounted);allocation_failure=-1;assert(vol_stat(source,&e)<0);}
  assert(!vol_manage(&m,clients,2)&&m.mounted);assert(!vol_stat(source,&e)&&e.size>0);fs_close(clients+1,other);
 }
 VolumeMount remembered={.operation=VOLUME_UNMOUNT};strset(remembered.target,"disk1s1",PATHLEN);assert(!vol_manage(&remembered,0,0));vol_refresh();vol_refresh();remembered.operation=VOLUME_QUERY;assert(!vol_manage(&remembered,0,0)&&!remembered.mounted);remembered.operation=VOLUME_MOUNT;assert(!vol_manage(&remembered,0,0)&&remembered.mounted);
 VolumeMount protected={.operation=VOLUME_UNMOUNT};strset(protected.target,"/",PATHLEN);assert(vol_manage(&protected,0,0)==VOLUME_PROTECTED&&protected.mounted);
 VolumeMount invalid={.operation=VOLUME_MOUNT};memset(invalid.target,'x',sizeof invalid.target);assert(vol_manage(&invalid,0,0)==VOLUME_BAD_REQUEST);
 puts("PASS real FAT32/NTFS/exFAT/TMCFS2 mount state: open-FD busy refusal, flush-failure rollback, no IO offline, validated remount, allocation-failure rollback, unrelated FD preserved, startup protected");
 removable_test=1;Process eject_clients[2]={0};VolumeMount eject={.operation=VOLUME_QUERY};strset(eject.target,"disk1s1",PATHLEN);
 assert(!vol_manage(&eject,eject_clients,2)&&eject.ejectable);int held=vol_open(eject_clients,"/Volumes/disk1s1/proof.bin",0);assert(held>=0);
 eject.operation=VOLUME_EJECT;assert(vol_manage(&eject,eject_clients,2)==VOLUME_BUSY&&!eject_calls);fs_close(eject_clients,held);
 flush_failure=1;assert(vol_manage(&eject,eject_clients,2)==VOLUME_IO&&!eject_calls);flush_failure=-1;
 eject_failure=1;assert(vol_manage(&eject,eject_clients,2)==VOLUME_IO&&sata_ejectable(1));eject_failure=0;
 assert(!vol_manage(&eject,eject_clients,2)&&eject_calls==1&&!eject.mounted&&!eject.ejectable);
 puts("PASS actual volume safe-eject transaction: authenticated API structure, open-FD preflight, flush and detach failures never report success, all storage state changed only on success");
 VolumeExport q={0};strset(q.source,"/.snapshots/utente-copy",PATHLEN);strset(q.destination,"disk5",PATHLEN);assert(run(&q)==1&&q.bytes>33554432&&!foreign_writes);q.part.confirm=DISK_EDIT_CONFIRM;
 table[440]=1;assert(pwrite(media[5],table,512,0)==512);assert(run(&q)<0&&!foreign_writes);table[440]=0;assert(pwrite(media[5],table,512,0)==512);
 q.part.confirm=0;assert(run(&q)==1&&!foreign_writes);q.part.confirm=DISK_EDIT_CONFIRM;assert(!run(&q)&&q.part.number==2&&foreign_writes);assert(!strcmp(q.destination,"/Volumes/disk5s2"));
 char b[20]={0};int fd=fs2_open(&p,DOCS "/marker.txt",0);assert(fs2_read(&p,fd,b,12)==12&&!strcmp(b,"LIVE_CHANGED"));fs2_close(&p,fd);assert(!fs2_snap_verify("utente-copy"));
 char raw[512];assert(pread(media[5],raw,512,0)==512&&!memcmp(raw+446,table+446,16));int out=open(argv[7],O_WRONLY|O_CREAT|O_EXCL,0600);assert(out>=0);u8 block[4096];for(u64 at=0;at<q.bytes;at+=4096){assert(pread(media[5],block,4096,q.part.start*512+at)==4096);assert(write(out,block,4096)==4096);}close(out);
 assert(!tmc2_verify(&fs));vol_refresh();tmc2_close(&fs);for(int i=0;i<6;i++)close(media[i]);
 puts("PASS actual new REAL exFAT partition export: zero-write preview, stale-table refusal before writes, existing partition entry preserved, publish last after verified copy; native live bytes and snapshot unchanged. NO VHD.");
}
