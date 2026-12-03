/* SPDX-License-Identifier: MIT
 * Mounted foreign/user data volumes: bounded partition-only read/write.
 * Device-relative byte bounds are enforced independently of each filesystem.
 * Startup data is an alias, not another mounted/duplicated native container.
 */
#include "../kernel/k.h"
#include "disklayout.h"
#include "foreign_volume.h"
#include "fs_contract.h"
#include "tmcbfs2.h"
#include "image_source.h"
typedef struct {u64 id,size,valid,start;int dir,flags;char name[48];} FvNode;
#include "volumes.h"
#define VOLUMES (SETUP_MAX_DISKS*DISK_PARTS)
typedef struct {int disk,number,type,offline;u64 base,sectors;Tmc2*native;char name[20];} Volume;
static Volume volumes[VOLUMES];static int nvolumes,discovered,inventory_error;static u32 generation=1;
static struct {int disk,type;u64 base,sectors;} offline_volumes[VOLUMES];
static int noffline;
extern int volume_current(void),volume_extent(u64*,u64*);
static DiskMap inventory;
/* Existing host-only filesystem fixtures do not link the physical block layer. */
extern unsigned sata_generation(void) __attribute__((weak));
extern int sata_ejectable(int) __attribute__((weak));
extern int sata_eject(int) __attribute__((weak));
extern int sata_readonly(int) __attribute__((weak));
extern int sata_is_image(int) __attribute__((weak));
typedef struct SourceView {struct SourceView*next;Volume volume;} SourceView;
static SourceView*source_views;
int vol_source_busy(int disk,u64 base,u64 sectors){
 for(SourceView*s=source_views;s;s=s->next)if(s->volume.disk==disk&&base<s->volume.base+s->volume.sectors&&s->volume.base<base+sectors)return 1;
 return 0;
}
int vol_source_write_blocked(int disk,u64 at,u32 n){return vol_source_busy(disk,at,n);}
static int readonly_volume(Volume*v){return vol_source_busy(v->disk,v->base,v->sectors)||v->type==FS_ISO9660||v->type==FS_APFS||filesystem_hfs(v->type)||(sata_readonly&&sata_readonly(v->disk));}
static unsigned media_generation;
static void media_refresh(void);
int vol_normalize(const char*p,char out[PATHLEN]){
 if(!p||*p!='/')return -1;unsigned used=0;
 while(*p){while(*p=='/')p++;const char*s=p;while(*p&&*p!='/')p++;size_t n=p-s;if(!n)break;
  if(n==1&&s[0]=='.')continue;if(n==2&&s[0]=='.'&&s[1]=='.'){while(used&&out[used-1]!='/')used--;if(used)used--;continue;}
  if(n>=NAMELEN||used+1+n>=PATHLEN)return -1;out[used++]='/';memcpy(out+used,s,n);used+=n;
 }if(!used)out[used++]='/';out[used]=0;return 0;
}
static int namespace(const char*p){return strlen(p)>=8&&!memcmp(p,"/Volumes",8)&&(!p[8]||p[8]=='/');}
int vol_reserved(const char*p){char q[PATHLEN];return !vol_normalize(p,q)&&namespace(q);}
static const char*startup(void){return boot.install_len?"tinymacOS Live":"Macintosh HD";}
static int bytes(void*x,u64 off,void*p,size_t len){
 Volume*v=x;u64 limit=v->sectors*512;if(v->offline||off>limit||len>limit-off)return -1;
 while(len){u8 sector[512];u64 lba=off/512;unsigned part=off%512,n=MIN(len,512-part);
  if(!part&&len>=512){unsigned blocks=MIN(len/512,128);n=blocks*512;if(sata_io(v->disk,v->base+lba,blocks,p,0))return -1;}
  else{if(sata_io(v->disk,v->base+lba,1,sector,0))return -1;memcpy(p,sector+part,n);}
  p=(u8*)p+n;len-=n;off+=n;
 }return 0;
}
static int sectors(void*x,u64 at,u32 n,void*p,int write){Volume*v=x;if(v->offline||!n||at>v->sectors||n>v->sectors-at)return -1;return sata_io(v->disk,v->base+at,n,p,write);}
static int read_sectors(void*x,u64 at,u32 n,void*p){return sectors(x,at,n,p,0);}
static int write_sectors(void*x,u64 at,u32 n,const void*p){return sectors(x,at,n,(void*)p,1);}
static int flush_volume(void*x){return sata_flush(((Volume*)x)->disk);}
static int page_read(void*x,u64 block,void*p){return block>=((Volume*)x)->sectors/32?-1:bytes(x,block*T2_BLOCK,p,T2_BLOCK);}
static int page_write(void*x,u64 b,const void*p){Volume*v=x;return b>=v->sectors/32?-1:sectors(v,b*32,32,(void*)p,1);}
static void*allocate(void*x,size_t n){(void)x;return n==4096?(void*)page_get():kmalloc(n);}
static void deallocate(void*x,void*p){(void)x;if(!p)return;if(kmalloc_owns(p))kfree(p);else page_put((u64)p);}
static ForeignIo foreign_io(Volume*v){return (ForeignIo){v,v->sectors,sata_logical_bytes(v->disk),read_sectors,readonly_volume(v)?NULL:write_sectors,flush_volume,allocate,deallocate,0};}
static int stat_foreign(Volume*v,const char*p,ForeignEntry*e){ForeignIo io=foreign_io(v);return v->type==FS_APFS?apfs_volume_stat(&io,p,e):filesystem_hfs(v->type)?hfs_volume_stat(&io,p,e):v->type==FS_ISO9660?iso_volume_stat(&io,p,e):v->type==FS_NTFS?nt_volume_stat(&io,p,e):fat_volume_stat(&io,p,e);}
static i64 data_foreign(Volume*v,const char*p,u64 off,void*b,size_t n,int w){ForeignIo io=foreign_io(v);if(w&&readonly_volume(v))return -1;return v->type==FS_APFS?(w?-1:apfs_volume_read(&io,p,off,b,n)):filesystem_hfs(v->type)?(w?-1:hfs_volume_read(&io,p,off,b,n)):v->type==FS_ISO9660?(w?-1:iso_volume_read(&io,p,off,b,n)):v->type==FS_NTFS?(w?nt_volume_write(&io,p,off,b,n):nt_volume_read(&io,p,off,b,n)):(w?fat_volume_write(&io,p,off,b,n):fat_volume_read(&io,p,off,b,n));}
static int foreign_entry(const ForeignEntry*e,Dirent*d){if(strlen(e->name)>=sizeof d->name)return -1;*d=(Dirent){.dir=e->dir,.ro=e->ro,.size=e->size};strset(d->name,e->name,sizeof d->name);return 0;}
void vol_refresh(void){
 fsrev++;
 /* Preserve explicit unmount across inventory rebuilds, including repeated
  * refresh calls before the next discovery. Never retain backend pointers. */
 if(discovered){noffline=0;for(int i=0;i<nvolumes;i++)if(volumes[i].offline){Volume*v=volumes+i;
  offline_volumes[noffline].disk=v->disk;offline_volumes[noffline].type=v->type;offline_volumes[noffline].base=v->base;offline_volumes[noffline++].sectors=v->sectors;
 }}
 for(int i=0;i<nvolumes;i++){Volume*v=volumes+i;if(v->native){tmc2_close(v->native);kfree(v->native);}}
 memset(volumes,0,sizeof volumes);nvolumes=0;inventory_error=0;discovered=0;if(++generation==0)generation=1;
}
static void media_refresh(void){
 unsigned now=sata_generation?sata_generation():0;
 if(now!=media_generation){media_generation=now;vol_refresh();}
}
static void discover(void){
 media_refresh();
 if(discovered)return;discovered=1;u64 current_base=0,current_size=0;int current=volume_current();volume_extent(&current_base,&current_size);
 for(int disk=0;disk<sata_count();disk++){
  Medium medium={sata_io,sata_flush,disk,sata_size(disk),0,sata_logical_bytes(disk)};
  int whole=sata_is_image&&sata_is_image(disk)?filesystem_probe(&medium,0,medium.z):FS_RAW;
  if(whole==FS_APFS||filesystem_hfs(whole)||whole==FS_ISO9660||whole==FS_FAT12||whole==FS_FAT16||whole==FS_FAT32||whole==FS_EXFAT||whole==FS_NTFS||whole==FS_NATIVE){
   memset(&inventory,0,sizeof inventory);inventory.safe=1;inventory.count=1;inventory.part[0]=(DiskPartition){.start=0,.sectors=medium.z,.number=1,.fs=whole};
  }else if(!(sata_is_image&&sata_is_image(disk)?partition_scan_image(&medium,&inventory):partition_scan(&medium,&inventory))||!inventory.safe)continue;
  for(int i=0;i<inventory.count;i++){DiskPartition*p=inventory.part+i;
   if(p->fs!=FS_FAT32&&p->fs!=FS_FAT12&&p->fs!=FS_FAT16&&p->fs!=FS_ISO9660&&p->fs!=FS_APFS&&!filesystem_hfs(p->fs)&&p->fs!=FS_NTFS&&p->fs!=FS_EXFAT&&!filesystem_native(p->fs))continue;
   if(disk==current&&p->start==current_base&&p->sectors==current_size)continue;
   /* Never expose ESP/Recovery/system payloads as user-native volumes. */
   if(!memcmp(p->type,esp_type,16)||!memcmp(p->type,src_type,16))continue;
   if(nvolumes>=VOLUMES){inventory_error=1;return;}Volume*v=volumes+nvolumes++;v->disk=disk;v->number=p->number;v->base=p->start;v->sectors=p->sectors;v->type=p->fs;
   for(int k=0;k<noffline;k++)if(offline_volumes[k].disk==disk&&offline_volumes[k].type==v->type&&offline_volumes[k].base==v->base&&offline_volumes[k].sectors==v->sectors){v->offline=1;break;}
   char num[24];strset(v->name,"disk",sizeof v->name);number(num,disk);append(v->name,num,sizeof v->name);append(v->name,"s",sizeof v->name);number(num,p->number);append(v->name,num,sizeof v->name);
  }
 }
}
static int mount(Volume*v){
 if(v->offline)return -1;
 if(v->native)return 0;u8 magic[512];if(bytes(v,0,magic,512))return -1;
 /* NOT fsctl_probe: this layer stores a Tmc2 and mounts it, so it may only
    accept media that this core can actually read. Asking the dispatcher "does
    anyone claim this?" and then mounting TMC2 regardless would mount the wrong
    filesystem the moment a second backend registers. The signature comes from
    TMCBFS2's own header, spelled once there.
    Remaining coupling: this layer must eventually mount *through* the contract
    so the claiming backend does the mount. Recorded, not hidden. */
 if(!memcmp(magic,T2_MAGIC,T2_MAGIC_LEN)){
  Tmc2*t=kmalloc(sizeof *t);if(!t)return -1;
  if(tmc2_mount(t,(T2Io){v,v->sectors/32,page_read,page_write,flush_volume,allocate,deallocate})){kfree(t);return -1;}v->native=t;return 0;
 }
 return -1;
}
/* -2 outside namespace/startup alias; -1 invalid; 0 root; index+1 volume. */
static int path(const char*input,char q[PATHLEN],const char**inner){
 if(vol_normalize(input,q)||!namespace(q))return -2;if(!q[8])return 0;
 char*name=q+9,*end=name;while(*end&&*end!='/')end++;char saved=*end;*end=0;
 if(eq(name,startup())){*end=saved;return -2;}discover();int found=-1;
 for(int i=0;i<nvolumes;i++)if(eq(name,volumes[i].name)){found=volumes[i].offline?-1:i+1;break;}*end=saved;*inner=saved?end:"/";return found;
}
static int resolve(Volume*v,const char*inner,FvNode*out){
 if(mount(v))return -1;FvNode n;
 n=(FvNode){.id=1,.dir=1};
 while(*inner){while(*inner=='/')inner++;if(!*inner)break;char name[48];unsigned len=0;while(*inner&&*inner!='/'){if(len>=47)return -1;name[len++]=*inner++;}name[len]=0;
  if(!n.dir)return -1;
  if(v->native){T2Entry e;if(tmc2_lookup(v->native,n.id,name,&e))return -1;n=(FvNode){.id=e.key,.size=e.size,.valid=e.size,.dir=e.kind==T2_DIR,.flags=(n.flags|e.reserved)&1};strset(n.name,e.name,48);}

 }*out=n;return 0;
}
static void entry(const FvNode*n,Dirent*d){*d=(Dirent){.id=n->id,.dir=n->dir,.ro=1,.size=n->size};strset(d->name,n->name,48);}
int vol_stat(const char*p,Dirent*d){
 char q[PATHLEN];const char*inner=0;int at=path(p,q,&inner);if(at==-2)return -2;if(at<0||!d)return -1;
 if(!at){*d=(Dirent){.dir=1,.ro=1};strset(d->name,"Volumes",48);return 0;}Volume*v=volumes+at-1;if(!filesystem_native(v->type)){ForeignEntry e;if(stat_foreign(v,inner,&e)||foreign_entry(&e,d))return -1;if(eq(inner,"/"))strset(d->name,v->name,48);return 0;}FvNode n;if(resolve(v,inner,&n))return -1;entry(&n,d);if(v->native)d->ro=(n.flags&1)||readonly_volume(v);if(eq(inner,"/"))strset(d->name,v->name,48);return 0;
}
int vol_list(const char*p,Dirent*d,int cap,int skip){
 char q[PATHLEN];const char*inner=0;int at=path(p,q,&inner);if(at==-2)return -2;if(at<0||cap<0||skip<0||(!d&&cap))return -1;
 if(!at){discover();if(inventory_error)return -1;int total=0,n=0;
  if(total++>=skip&&n<cap){d[n]=(Dirent){.dir=1,.ro=1};strset(d[n++].name,startup(),48);}
  for(int i=0;i<nvolumes&&n<cap;i++){
   /* Failed mounts are not silently presented as empty readable folders. */
   if(total++<skip)continue;d[n]=(Dirent){.id=i+1,.dir=1,.ro=readonly_volume(volumes+i)};strset(d[n++].name,volumes[i].name,48);
  }return n;
 }
 Volume*v=volumes+at-1;if(!filesystem_native(v->type)){if(!cap)return 0;ForeignIo io=foreign_io(v);ForeignEntry*page=kmalloc(sizeof *page*MIN(cap,8));if(!page)return -1;int n=0;while(n<cap){int want=MIN(cap-n,8),r=v->type==FS_APFS?apfs_volume_list(&io,inner,page,want,skip+n):filesystem_hfs(v->type)?hfs_volume_list(&io,inner,page,want,skip+n):v->type==FS_ISO9660?iso_volume_list(&io,inner,page,want,skip+n):v->type==FS_NTFS?nt_volume_list(&io,inner,page,want,skip+n):fat_volume_list(&io,inner,page,want,skip+n);if(r<0){n=-1;break;}for(int j=0;j<r;j++)if(foreign_entry(page+j,d+n+j)){n=-1;goto listed;}n+=r;if(r<want)break;}listed:kfree(page);return n;}FvNode parent;if(resolve(v,inner,&parent)||!parent.dir)return -1;u64 cookie=0;int n=0,r=0;
 if(v->native){T2Entry e;while(n<cap&&(r=tmc2_readdir(v->native,parent.id,&cookie,&e))==1){if(skip){skip--;continue;}d[n]=(Dirent){.id=e.key,.dir=e.kind==T2_DIR,.ro=((parent.flags|e.reserved)&1)||readonly_volume(v),.size=e.size};strset(d[n++].name,e.name,48);}}

 return r<0?-1:n;
}
int vol_open(Process*p,const char*name,int write){
 char q[PATHLEN];const char*inner=0;int at=path(name,q,&inner);if(at==-2)return -2;if(at<=0)return -1;Volume*v=volumes+at-1;
 if(write&&readonly_volume(v))return -1;
 if(!filesystem_native(v->type)){ForeignEntry e;if(stat_foreign(v,inner,&e)||e.dir||(write&&e.ro))return -1;for(int fd=0;fd<12;fd++)if(!p->fd[fd].id){p->fd[fd]=(FD){.id=-1,.backend=4,.write=write,.snapshot=((u64)generation<<32)|(at-1)};strset(p->fd[fd].foreign_path,inner,PATHLEN);return fd;}return -1;}
 FvNode n;if(resolve(v,inner,&n)||n.dir||(write&&(!v->native||n.flags&1)))return -1;
 for(int fd=0;fd<12;fd++)if(!p->fd[fd].id){p->fd[fd]=(FD){.id=-1,.backend=v->native?5:4,.gen=n.start,.write=v->native?write:n.flags,.inode=v->native?n.id:n.size,.snapshot=((u64)generation<<32)|(at-1),.foreign_valid=n.valid};
  /* NTFS uses an MFT ID; all other foreign files use a cluster/slot index. */

  return fd;
 }return -1;
}
int vol_read(Process*p,int fd,void*out,int count){
 media_refresh();
 if(fd<0||fd>=12||count<0||(!out&&count))return -1;FD*f=p->fd+fd;unsigned at=(u32)f->snapshot;
 if((f->backend!=4&&f->backend!=5)||!f->id||(f->snapshot>>32)!=generation||at>=(unsigned)nvolumes||volumes[at].offline)return -1;Volume*v=volumes+at;i64 r;
 if(f->backend==5)r=tmc2_read(v->native,f->inode,f->at,out,count);

 else r=data_foreign(v,f->foreign_path,f->at,out,count,0);
 if(r>=0)f->at+=r;return r;
}
int vol_seek(Process*p,int fd,u64 off){media_refresh();if(fd<0||fd>=12||off>T2_MAX_BYTES)return -1;FD*f=p->fd+fd;if(!f->id||(f->backend!=4&&f->backend!=5)||(f->snapshot>>32)!=generation||(u32)f->snapshot>=(unsigned)nvolumes||volumes[(u32)f->snapshot].offline)return -1;f->at=off;return 0;}
int vol_exportable(const char*p){char q[PATHLEN];const char*inner=0;int at=path(p,q,&inner);if(at<=0||!eq(inner,"/"))return 0;Volume*v=volumes+at-1;return filesystem_native(v->type)&&!mount(v);}

int vol_write(Process*p,int fd,const void*data,int count){
 media_refresh();
 if(fd<0||fd>=12||count<0||(!data&&count))return -1;FD*f=p->fd+fd;unsigned at=(u32)f->snapshot;
 if((f->backend!=4&&f->backend!=5)||!f->id||!f->write||(f->snapshot>>32)!=generation||at>=(unsigned)nvolumes||volumes[at].offline)return -1;
 Volume*v=volumes+at;i64 r;
 if(readonly_volume(v))return -1;
 if(f->backend==5){T2Entry e;if(!v->native||tmc2_stat(v->native,f->inode,&e)||e.reserved&1)return -1;r=tmc2_write(v->native,f->inode,f->at,data,count);if(r>=0&&tmc2_truncate(v->native,f->inode,f->at+r))r=-1;}else r=data_foreign(v,f->foreign_path,f->at,(void*)data,count,1);if(r>=0){f->at+=r;fsrev++;}return r;
}
static int native_parent(Volume*v,const char*p,FvNode*parent,char name[48]){char q[PATHLEN];strset(q,p,PATHLEN);int at=strlen(q);while(at&&q[at-1]!='/')at--;if(!at||!q[at]||strlen(q+at)>=48)return -1;strset(name,q+at,48);if(at==1)q[1]=0;else q[at-1]=0;if(resolve(v,q,parent)||!v->native||!parent->dir||(parent->flags&1))return -1;return 0;}
int vol_create(const char*p,int dir){char q[PATHLEN];const char*inner=0;int at=path(p,q,&inner);if(at==-2)return -2;if(at<=0||eq(inner,"/"))return -1;Volume*v=volumes+at-1;
 if(readonly_volume(v))return -1;
 fsrev++;if(filesystem_native(v->type)){FvNode parent;char name[48];u64 id;return native_parent(v,inner,&parent,name)?-1:tmc2_create(v->native,parent.id,name,dir?T2_DIR:T2_FILE,&id);}
 ForeignIo io=foreign_io(v);return (v->type==FS_NTFS?nt_volume_create(&io,inner,dir):fat_volume_create(&io,inner,dir))? -1:0;}
typedef struct {ForeignEntry entry,child;char path[PATHLEN];} ForeignRemoveFrame;
static int remove_foreign(Volume*v,const char*p,unsigned flags,unsigned depth){
 if(depth>48)return -REMOVE_BAD_PATH;
 ForeignRemoveFrame*f=kmalloc(sizeof *f);if(!f)return -REMOVE_IO;int result=-REMOVE_BAD_PATH;
 if(stat_foreign(v,p,&f->entry))goto done;if(f->entry.ro){result=-REMOVE_READ_ONLY;goto done;}
 if(((flags&REMOVE_FILE_ONLY)&&f->entry.dir)||((flags&REMOVE_DIR_ONLY)&&!f->entry.dir)){result=-REMOVE_WRONG_TYPE;goto done;}
 ForeignIo io=foreign_io(v);
 if(f->entry.dir&&(flags&REMOVE_RECURSIVE)){for(;;){
  int r=v->type==FS_NTFS?nt_volume_list(&io,p,&f->child,1,0):fat_volume_list(&io,p,&f->child,1,0);
  if(r<0){result=-REMOVE_IO;goto done;}if(!r)break;
  if(r!=1||strlen(p)+strlen(f->child.name)+2>PATHLEN){result=-REMOVE_BAD_PATH;goto done;}
  strset(f->path,p,PATHLEN);append(f->path,"/",PATHLEN);append(f->path,f->child.name,PATHLEN);
  result=remove_foreign(v,f->path,REMOVE_RECURSIVE,depth+1);if(result)goto done;
 }}
 int r=v->type==FS_NTFS?nt_volume_remove(&io,p):fat_volume_remove(&io,p);result=!r?0:r==FOREIGN_NOT_EMPTY?-REMOVE_NOT_EMPTY:r==FOREIGN_READ_ONLY?-REMOVE_READ_ONLY:-REMOVE_IO;
 done:kfree(f);return result;
}
static int remove_native(Volume*v,u64 id,unsigned flags,unsigned depth,int apply){
 T2Entry e;if(depth>48||tmc2_stat(v->native,id,&e))return -REMOVE_IO;if(e.reserved&1)return -REMOVE_READ_ONLY;
 if(((flags&REMOVE_FILE_ONLY)&&e.kind==T2_DIR)||((flags&REMOVE_DIR_ONLY)&&e.kind!=T2_DIR))return -REMOVE_WRONG_TYPE;
 if(e.kind==T2_DIR){u64 cookie=0;T2Entry child;int r;while((r=tmc2_readdir(v->native,id,&cookie,&child))==1){if(!(flags&REMOVE_RECURSIVE))return -REMOVE_NOT_EMPTY;r=remove_native(v,child.key,REMOVE_RECURSIVE,depth+1,apply);if(r)return r;}if(r<0)return -REMOVE_IO;}
 return !apply?0:tmc2_remove(v->native,id)?-REMOVE_IO:0;
}
int vol_remove(const char*p,unsigned flags){char q[PATHLEN];const char*inner=0;int at=path(p,q,&inner);if(at==-2)return -2;if(at<=0||eq(inner,"/"))return -REMOVE_READ_ONLY;Volume*v=volumes+at-1;
 if(readonly_volume(v))return -REMOVE_READ_ONLY;
 if(filesystem_native(v->type)){FvNode n;if(resolve(v,inner,&n)||!v->native)return -REMOVE_READ_ONLY;if(n.flags&1)return -REMOVE_READ_ONLY;fsrev++;if(++generation==0)generation=1;int r=remove_native(v,n.id,flags,0,0);return r?r:remove_native(v,n.id,flags,0,1);}
 fsrev++;if(++generation==0)generation=1;return remove_foreign(v,inner,flags,0);}
/* -3 = a cross-filesystem move; copy/verify/remove is handled by fs_move. */
int vol_move(const char*a,const char*b){char qa[PATHLEN],qb[PATHLEN];const char*pa=0,*pb=0;int ia=path(a,qa,&pa),ib=path(b,qb,&pb);if(ia==-2&&ib==-2)return -2;if(ia<=0||ib<=0)return (ia==-2||ib==-2)?-3:-1;if(ia!=ib)return -3;Volume*v=volumes+ia-1;if(readonly_volume(v))return -1;if(eq(pa,"/")||eq(pb,"/"))return -1;
 if(filesystem_native(v->type)){FvNode n,parent;char name[48];if(resolve(v,pa,&n)||!v->native||(n.flags&1)||native_parent(v,pb,&parent,name))return -1;fsrev++;if(++generation==0)generation=1;return tmc2_move(v->native,n.id,parent.id,name);}
 fsrev++;if(++generation==0)generation=1;ForeignIo io=foreign_io(v);return (v->type==FS_NTFS?nt_volume_move(&io,pa,pb):fat_volume_move(&io,pa,pb))?-1:0;}

/* fs_gate held for the complete state/FD/flush transaction. Never refresh the
 * whole namespace here: that would invalidate unrelated volumes' open FDs. */
static int mount_result(VolumeMount*q,int status,const char*message){q->status=status;strset(q->message,message,sizeof q->message);return status;}
int vol_manage(VolumeMount*q,const Process*processes,int count){
 if(!q)return VOLUME_BAD_REQUEST;
 q->mounted=q->managed=q->ejectable=0;q->message[0]=0;
 int length=0;while(length<PATHLEN&&q->target[length])length++;
 if(count<0||count>NPROC||(!processes&&count)||q->operation<VOLUME_QUERY||q->operation>VOLUME_EJECT||length==PATHLEN)return mount_result(q,VOLUME_BAD_REQUEST,"Richiesta non valida.");
 char normalized[PATHLEN],name[48];
 if(q->target[0]=='/'){
  if(vol_normalize(q->target,normalized))return mount_result(q,VOLUME_BAD_REQUEST,"Percorso non valido.");
  if(eq(normalized,"/")){q->mounted=1;return mount_result(q,q->operation==VOLUME_QUERY?0:VOLUME_PROTECTED,"Volume di avvio: sempre montato.");}
  if(!namespace(normalized)||normalized[8]!='/'||strchr(normalized+9,'/'))return mount_result(q,VOLUME_BAD_REQUEST,"Seleziona la radice del volume.");
  strset(name,normalized+9,sizeof name);
 }else{
  if(strlen(q->target)>=sizeof name||strchr(q->target,'/'))return mount_result(q,VOLUME_BAD_REQUEST,"Identificatore non valido.");
  strset(name,q->target,sizeof name);
 }
 if(eq(name,startup())){q->mounted=1;return mount_result(q,q->operation==VOLUME_QUERY?0:VOLUME_PROTECTED,"Volume di avvio: sempre montato.");}
 discover();int index=-1;
 for(int i=0;i<nvolumes;i++)if(eq(name,volumes[i].name)){index=i;break;}
 if(index<0)return mount_result(q,VOLUME_NOT_FOUND,"Volume dati non disponibile o protetto.");
 Volume*v=volumes+index;q->managed=1;q->mounted=!v->offline;q->ejectable=sata_ejectable&&sata_ejectable(v->disk);
 if(q->operation==VOLUME_QUERY)return mount_result(q,0,q->mounted?"Montato.":"Non montato.");
 if(q->operation==VOLUME_EJECT){
  int disk=v->disk;
  if(vol_source_busy(disk,0,sata_size(disk)))return mount_result(q,VOLUME_BUSY,"Dispositivo usato come sorgente di un’immagine collegata.");
  if(disk==volume_current())return mount_result(q,VOLUME_PROTECTED,"Disco di avvio: non espellibile.");
  if(!q->ejectable||!sata_eject)return mount_result(q,VOLUME_PROTECTED,"Dispositivo non espellibile.");
  /* Preflight EVERY sibling volume before flushing or closing ANY backend. */
  for(int p=0;p<count;p++)for(int f=0;f<12;f++){
   const FD*fd=&processes[p].fd[f];unsigned at=(u32)fd->snapshot;
   if(fd->id&&(fd->backend==4||fd->backend==5)&&(fd->snapshot>>32)==generation&&at<(unsigned)nvolumes&&volumes[at].disk==disk)return mount_result(q,VOLUME_BUSY,"Dispositivo in uso: chiudi i documenti aperti.");
  }
  if(sata_flush(disk)||sata_eject(disk))return mount_result(q,VOLUME_IO,"Espulsione non completata: non rimuovere il dispositivo.");
  /* Refresh lazily after the transaction; existing generation protection
   * invalidates old external FDs. No unrelated HID/device deconfiguration. */
  q->mounted=q->ejectable=0;vol_refresh();
  return mount_result(q,0,"Dispositivo espulso. Puoi rimuoverlo.");
 }
 if(q->operation==VOLUME_UNMOUNT){
  if(vol_source_busy(v->disk,v->base,v->sectors))return mount_result(q,VOLUME_BUSY,"Volume usato come sorgente di un’immagine collegata.");
  if(v->offline)return mount_result(q,0,"Volume già smontato.");
  for(int p=0;p<count;p++)for(int f=0;f<12;f++){
   const FD*fd=&processes[p].fd[f];
   if(fd->id&&(fd->backend==4||fd->backend==5)&&(fd->snapshot>>32)==generation&&(u32)fd->snapshot==(unsigned)index)return mount_result(q,VOLUME_BUSY,"Volume in uso: chiudi i documenti aperti.");
  }
  if(flush_volume(v))return mount_result(q,VOLUME_IO,"Scrittura non completata: volume ancora montato.");
  if(v->native){tmc2_close(v->native);kfree(v->native);v->native=0;}
  v->offline=1;q->mounted=0;fsrev++;
  return mount_result(q,0,"Volume smontato.");
 }
 if(!v->offline)return mount_result(q,0,"Volume già montato.");
 v->offline=0;int rc;
 if(filesystem_native(v->type))rc=mount(v);
 else{ForeignEntry entry;rc=stat_foreign(v,"/",&entry);if(!rc&&!entry.dir)rc=-1;}
 if(rc){v->offline=1;return mount_result(q,VOLUME_IO,"Impossibile montare il volume.");}
 q->mounted=1;fsrev++;return mount_result(q,0,"Volume montato.");
}

int vol_disk_busy(int disk,const Process*processes,int count){
 discover();if(vol_source_busy(disk,0,sata_size(disk))||count<0||count>NPROC||(!processes&&count))return 1;
 for(int p=0;p<count;p++)for(int f=0;f<12;f++){const FD*fd=&processes[p].fd[f];unsigned at=(u32)fd->snapshot;
  if(fd->id&&(fd->backend==4||fd->backend==5)&&(fd->snapshot>>32)==generation&&at<(unsigned)nvolumes&&volumes[at].disk==disk)return 1;
 }return 0;
}

/* Stable source views never retain a pointer into the refreshable inventory.
 * Freeze the source partition while attached, including existing writable
 * FDs and direct block writes. This prevents inode reuse, alias-based changes,
 * FAT reallocations and external TMCFS2 collection invalidating source data. */
int vol_source_open(const char*input,const Process*processes,int count,ForeignIo*out,char inner_out[PATHLEN],int*type,int*disk){
 if(!out||!type||!disk||!inner_out||count<0||count>NPROC||(!processes&&count))return -1;
 char q[PATHLEN];const char*inner=NULL;int at=path(input,q,&inner);if(at==-2)return -2;if(at<=0)return -1;Volume*v=volumes+at-1;
 for(int pi=0;pi<count;pi++)for(int f=0;f<12;f++){
  const FD*fd=&processes[pi].fd[f];if(fd->id&&fd->write&&(fd->backend==4||fd->backend==5)&&(fd->snapshot>>32)==generation&&(u32)fd->snapshot==(unsigned)(at-1))return -1;
 }
 if(sata_flush(v->disk))return -1;SourceView*s=kmalloc(sizeof *s);if(!s)return -1;
 memset(s,0,sizeof *s);s->volume=*v;s->volume.native=NULL;s->next=source_views;source_views=s;
 *out=foreign_io(&s->volume);out->write=NULL;strset(inner_out,inner,PATHLEN);*type=v->type;*disk=v->disk;return 0;
}
void vol_source_close(ForeignIo*io){
 if(!io)return;SourceView**link=&source_views;
 while(*link){SourceView*s=*link;if(io->context==&s->volume){*link=s->next;kfree(s);memset(io,0,sizeof *io);return;}link=&s->next;}
}
