/* SPDX-License-Identifier: MIT
 * Neutral native-filesystem dispatcher.
 *
 * Backends register in priority order. The first backend that answers with
 * anything other than FS_CTL_NOENT wins, and its answer is returned verbatim,
 * errors included. Retrying past an error is what would let the kernel write to
 * the wrong filesystem after an APFS failure, so it is forbidden here rather
 * than left to each call site to remember.
 */
#include "../kernel/k.h"
#include "fs_contract.h"
#include "partition.h"



#define FSCTL_MAX 4
static FsMount *slots[FSCTL_MAX];
static unsigned nslots;
static FsMount *rootfs;

void fsctl_reset(void){for(unsigned j=0;j<nslots;j++)slots[j]=0;nslots=0;rootfs=0;}

int fsctl_register(FsMount *m){
 if(!m||!m->ops||nslots>=FSCTL_MAX)return -1;
 if(!rootfs)rootfs=m;
 slots[nslots++]=m;
 return 0;
}

FsMount *fsctl_root(void){return rootfs;}

/* Walk the backends. `fn` receives the mount and the caller's arguments; a
 * backend that has no opinion returns FS_CTL_NOENT and the walk continues. */
const char *fsctl_backend_name(void){
 return rootfs&&rootfs->ops->name?rootfs->ops->name:"none";
}

/* A backend declares the format it writes. If it does not, it has no business
 * being shown to a user under some other name, so we refuse to invent one. */
const char *fsctl_format_name(void){
 if(!rootfs||!rootfs->ops)return "Filesystem";
 if(!rootfs->format_name)return rootfs->ops->name;
 return rootfs->format_name;
}

u32 fsctl_capabilities(void){
 u32 all=0;
 for(unsigned j=0;j<nslots;j++)if(slots[j]->ops->capabilities)all|=slots[j]->ops->capabilities(slots[j]);
 return all;
}

int fsctl_stat(const char*p,Dirent*out){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->stat)continue;
  int r=m->ops->stat(m,p,out);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_list(const char*p,Dirent*out,int cap,int skip){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->list)continue;
  int r=m->ops->list(m,p,out,cap,skip);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_create(const char*p,int dir){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->create)continue;
  int r=m->ops->create(m,p,dir);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_remove(const char*p,unsigned flags){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->remove)continue;
  int r=m->ops->remove(m,p,flags);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_move(const char*from,const char*to){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->move)continue;
  int r=m->ops->move(m,from,to);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_touch(const char*p){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->touch)continue;
  int r=m->ops->touch(m,p);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_open(struct Process*p,const char*path,int w){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->open)continue;
  int r=m->ops->open(m,p,path,w);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_close(struct Process*p,int fd){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->close)continue;
  int r=m->ops->close(m,p,fd);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
i64 fsctl_read(struct Process*p,int fd,void*b,int n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->read)continue;
  i64 r=m->ops->read(m,p,fd,b,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
i64 fsctl_write(struct Process*p,int fd,const void*b,int n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->write)continue;
  i64 r=m->ops->write(m,p,fd,b,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_seek(struct Process*p,int fd,u64 off){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->seek)continue;
  int r=m->ops->seek(m,p,fd,off);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
i64 fsctl_write_at(struct Process*p,int fd,u64 off,const void*b,size_t n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->write_at)continue;
  i64 r=m->ops->write_at(m,p,fd,off,b,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_account(int slot,void*b,int w){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->account)continue;
  int r=m->ops->account(m,slot,b,w);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_prefs(void){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->prefs)continue;
  int r=m->ops->prefs(m);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_home_bind(const char*name){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->home_bind)continue;
  int r=m->ops->home_bind(m,name);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_create(const char*n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_create)continue;
  int r=m->ops->snap_create(m,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_list(void*out,int cap){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_list)continue;
  int r=m->ops->snap_list(m,out,cap);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_page(void*out,int cap,int skip){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_page)continue;
  int r=m->ops->snap_page(m,out,cap,skip);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_restore(const char*n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_restore)continue;
  int r=m->ops->snap_restore(m,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_delete(const char*n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_delete)continue;
  int r=m->ops->snap_delete(m,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_snap_verify(const char*n){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->snap_verify)continue;
  int r=m->ops->snap_verify(m,n);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_info(FsInfo*out){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->info)continue;
  int r=m->ops->info(m,out);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}
int fsctl_enc(int op,const char*pw,EncInfo*out){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->enc)continue;
  int r=m->ops->enc(m,op,pw,out);if(r!=FS_CTL_NOENT)return r;}
 return FS_CTL_NOENT;
}

/* Recognition runs against a disk that may hold anything, so a backend that
 * cannot read the block answers FS_PROBE_READ_ERROR and stops the walk: the
 * medium could not be classified and guessing would be worse than saying so. */
int fsctl_probe(const void*b,u64 base,int*fs){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];if(!m->ops->probe)continue;
  int r=m->ops->probe(b,base);
  if(r==FS_PROBE_READ_ERROR)return FS_CTL_IO;
  if(r==FS_PROBE_YES){if(fs)*fs=m->ops->partition_fs;return FS_CTL_OK;}}
 return FS_CTL_NOENT;
}

/* The partition signature type the native backend owns. It travels with the
 * backend so that formatting a partition stamps the type of the filesystem
 * actually being written, not one a shared table remembers. */
const u8*fsctl_partition_type(void){
 for(unsigned j=0;j<nslots;j++){FsMount*m=slots[j];
  if(!m->ops->partition_type)continue;
  if(m==rootfs||!rootfs)return m->ops->partition_type;}
 if(rootfs&&rootfs->ops->partition_type)return rootfs->ops->partition_type;
 for(unsigned j=0;j<nslots;j++)if(slots[j]->ops->partition_type)return slots[j]->ops->partition_type;
 return 0;
}
