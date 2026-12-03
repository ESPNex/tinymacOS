/* SPDX-License-Identifier: MIT
 * Serialized native and foreign-volume namespace.
 *
 * The native filesystem is no longer named here. Every native operation goes
 * through the neutral contract (fs_contract.h), which asks the registered
 * backends. TMCBFS2 is one such backend, registered from fs_init(); APFS will
 * be another. Nothing in this file mentions a filesystem format, so replacing
 * the backend does not mean editing the namespace.
 */
#include "../kernel/k.h"
#include "fs_contract.h"
#include "home_name.h"
#include "volumes.h"
u32 persistent, fsrev, usednodes, theme, wall, dock, reduce_motion, opaque, dark;
RecSpin fs_gate;
int fs_tmcbfs2_register(void);
/* Kernel state export for the installer. Not a mount operation, so it is not in
 * the filesystem contract; it serialises live kernel state, not volume content. */
int fs2_snapshot(void*,u32);

/* Registration order is priority order. TMCBFS2 is the only backend today, so
 * it is also the root. When APFS can serve a root volume it registers first and
 * this becomes the fallback, with no change to the call sites below.
 *
 * The backend completes its own mount during registration: fs2_mount() panics
 * rather than failing softly when the volume is absent or encrypted-locked,
 * which is why registering is the last thing that happens in this function. */
void fs_init(void){
 if(fs_tmcbfs2_register())panic("no native filesystem backend; disks untouched",0,0);
 if(!fsctl_root())panic("native filesystem did not mount; disks untouched",0,0);
}
int fs_home_bind(const char*name){
 if(!home_name_valid(name)||boot.recovery)return -3;
 u32 fl;rec_lock(&fs_gate,&fl);int r=fsctl_home_bind(name);rec_unlock(&fs_gate,fl);
 return r==FS_CTL_OK?0:r;
}
int fs_stat(const char *p, Dirent *d)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r=vol_stat?vol_stat(p,d):FS_CTL_NOENT;
    if(r==FS_CTL_NOENT)r=fsctl_stat(p,d);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_list(const char *p, Dirent *d, int cap, int skip)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r=vol_list?vol_list(p,d,cap,skip):FS_CTL_NOENT;
    if(r==FS_CTL_NOENT)r=fsctl_list(p,d,cap,skip);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_create(const char *p, int dir)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r=vol_create?vol_create(p,dir):FS_CTL_NOENT;if(r==FS_CTL_NOENT)r=fsctl_create(p,dir);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_remove(const char *p)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r=vol_remove?vol_remove(p,0):FS_CTL_NOENT;if(r==FS_CTL_NOENT&&!(vol_reserved&&vol_reserved(p)))r=fsctl_remove(p,0);
    rec_unlock(&fs_gate, fl);
    return r;
}
int fs_remove_flags(const char *p,unsigned flags)
{
    u32 fl;rec_lock(&fs_gate,&fl);
    int r=vol_remove?vol_remove(p,flags):FS_CTL_NOENT;if(r==FS_CTL_NOENT&&!(vol_reserved&&vol_reserved(p)))r=fsctl_remove(p,flags);
    rec_unlock(&fs_gate,fl);return r;
}

typedef struct {Dirent entry,exists,child;char a[PATHLEN],b[PATHLEN];} CrossFrame;
static int cross_copy(Process*files,const char*src,const char*dst,unsigned depth,u8*buf,u8*check){
 if(depth>48)return -1;
 /* Per-depth storage is owned and released on every exit, not multiplied on
  * a 64 KiB task stack. fs_gate serializes namespace lifetime, not the heap. */
 CrossFrame*f=kmalloc(sizeof *f);if(!f)return -1;int result=-1,in=-1,out=-1;
 if(fs_stat(src,&f->entry)||!fs_stat(dst,&f->exists)||fs_create(dst,f->entry.dir))goto done;
 if(f->entry.dir){int skip=0,r;
  while((r=fs_list(src,&f->child,1,skip))>0){
   if(r!=1||skip==0x7fffffff||strlen(src)+strlen(f->child.name)+2>PATHLEN||strlen(dst)+strlen(f->child.name)+2>PATHLEN)goto done;skip++;
   strset(f->a,src,PATHLEN);append(f->a,"/",PATHLEN);append(f->a,f->child.name,PATHLEN);
   strset(f->b,dst,PATHLEN);append(f->b,"/",PATHLEN);append(f->b,f->child.name,PATHLEN);
   if(cross_copy(files,f->a,f->b,depth+1,buf,check))goto done;
  }result=r<0?-1:0;goto done;
 }
 in=fs_open(files,src,0);out=fs_open(files,dst,1);if(in<0||out<0)goto done;
 u64 at=0;while(at<f->entry.size){int n=MIN(4096,f->entry.size-at);if(fs_read(files,in,buf,n)!=n||fs_write(files,out,buf,n)!=n||fs_seek(files,out,at)||fs_read(files,out,check,n)!=n||memcmp(buf,check,n))goto done;at+=n;}result=0;
 done:if(in>=0)fs_close(files,in);if(out>=0)fs_close(files,out);kfree(f);return result;
}
static int cross_move(const char*a,const char*b){
 char src[PATHLEN],dst[PATHLEN];Dirent e,exists;if(!vol_normalize||vol_normalize(a,src)||vol_normalize(b,dst)||eq(src,"/")||fs_stat(src,&e)||e.ro||!fs_stat(dst,&exists))return -1;
 size_t n=strlen(src);if(!memcmp(src,dst,MIN(n,strlen(dst)))&&strlen(dst)>=n&&(!dst[n]||dst[n]=='/'))return -1;
 Process*files=kmalloc(sizeof *files);u8*buffer=kmalloc(8192);if(!files||!buffer){kfree(files);kfree(buffer);return -1;}memset(files,0,sizeof *files);
 int r=cross_copy(files,src,dst,0,buffer,buffer+4096);
 if(!r)r=fs_remove_flags(src,e.dir?REMOVE_RECURSIVE:REMOVE_FILE_ONLY);
 /* A failed copy leaves the source untouched; keep any destination as an
  * explicitly failed partial copy, never report that the move succeeded. */
 kfree(buffer);kfree(files);return r;
}
int fs_move(const char *p, const char *q)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    /* A foreign volume answers -3 for "these two paths are on different
     * filesystems", which is what the copy-then-delete fallback is for. That
     * answer comes from the volume layer, never from the native backend: the
     * native backend returns 0 or -1, so an unsupported native move must not
     * trigger a copy. */
    int r=vol_move?vol_move(p,q):FS_CTL_NOENT;
    if(r==FS_CTL_NOENT)r=fsctl_move(p,q);
    else if(r==FS_CTL_UNSUPPORTED)r=cross_move(p,q);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_open(Process *p, const char *path, int w)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r=vol_open?vol_open(p,path,w):FS_CTL_NOENT;
    if(r==FS_CTL_NOENT)r=fsctl_open(p,path,w);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_close(Process *p, int fd)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r;
    if(fd>=0&&fd<12&&p->fd[fd].id&&(p->fd[fd].backend==4||p->fd[fd].backend==5)){memset(p->fd+fd,0,sizeof(FD));r=0;}
    else r=fsctl_close(p,fd);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_read(Process *p, int d, void *b, int n)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int foreign=d>=0&&d<12&&(p->fd[d].backend==4||p->fd[d].backend==5);
    int r=foreign?(vol_read?vol_read(p,d,b,n):-1):fsctl_read(p,d,b,n);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_write(Process *p, int d, const void *b, int n)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int foreign=d>=0&&d<12&&(p->fd[d].backend==4||p->fd[d].backend==5);
    int r=foreign?(vol_write?vol_write(p,d,b,n):-1):fsctl_write(p,d,b,n);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_saveprefs(void)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_prefs()==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_seek(Process *p, int d, u64 off)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int foreign=d>=0&&d<12&&(p->fd[d].backend==4||p->fd[d].backend==5);
    int r=foreign?(vol_seek?vol_seek(p,d,off):-1):fsctl_seek(p,d,off);
    rec_unlock(&fs_gate, fl);
    return r;
}

int account_sector(int slot, void *buf, int wr)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_account(slot,buf,wr);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snapshot(void *buf, u32 n)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    /* The kernel export sink is not a mount operation: it serialises live
     * kernel state for the installer, not filesystem content. It stays bound to
     * the backend that owns that state. */
    int r = fs2_snapshot(buf,n);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_create(const char *name)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_snap_create(name)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_list(void *out, int cap)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_snap_list(out,cap);
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_page(void*out,int cap,int skip)
{
 if(cap<0||skip<0||(!out&&cap))return -1;u32 fl;rec_lock(&fs_gate,&fl);int r;
 r=fsctl_snap_page(out,cap,skip);
 rec_unlock(&fs_gate,fl);return r;
}

int fs_snap_restore(const char *name)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_snap_restore(name)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_verify(const char *name)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_snap_verify(name)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_delete(const char *name)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_snap_delete(name)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_snap_info(FsInfo *f)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_info(f)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_enc(int sub, const char *pass, EncInfo *out)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r = fsctl_enc(sub,pass,out)==FS_CTL_OK?0:-1;
    rec_unlock(&fs_gate, fl);
    return r;
}

int fs_touch(const char *p)
{
    u32 fl;
    rec_lock(&fs_gate, &fl);
    int r;if(vol_reserved&&vol_reserved(p)){Dirent e;r=fs_stat(p,&e);r=!r?(e.ro?-1:0):(vol_create?vol_create(p,0):-1);}else r=fsctl_touch(p);
    rec_unlock(&fs_gate, fl);
    return r;
}

/* What the installer and Disk Utility display. Composed from the mounted
 * backend so no screen hard-codes a filesystem name. */
const char *fs_format_name(void){return fsctl_format_name();}

int fs_volume_manage(VolumeMount*q){
 u32 flags;rec_lock(&fs_gate,&flags);
 int r=vol_manage(q,proc,NPROC);
 rec_unlock(&fs_gate,flags);return r;
}
