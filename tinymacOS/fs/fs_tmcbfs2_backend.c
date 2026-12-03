/* SPDX-License-Identifier: MIT
 * TMCBFS2 behind the neutral contract.
 *
 * This adapter adds no behaviour: every entry point forwards to the existing
 * fs2_* implementation and only translates the return convention. The static
 * assertions and the tests/test-fs-contract.sh pass-through check exist to keep
 * it that way, because a silent change of semantics here would move the system
 * filesystem without any test noticing.
 *
 * TMCBFS2 keeps a single global mount (the boot volume), so the adapter always
 * answers for that mount and never returns FS_CTL_NOENT: if it is registered,
 * it is authoritative. That is what the system does today.
 */
#include "../kernel/k.h"
#include "fs_contract.h"
#include "fs2_runtime.h"

/* The namespace already uses -2 for "not mine, try the next backend" and -3
 * for "refused". The neutral constants must keep those values or every existing
 * call site silently changes meaning. */
_Static_assert(FS_CTL_NOENT == -2, "namespace fallback code must stay -2");
_Static_assert(FS_CTL_UNSUPPORTED == -3, "namespace refusal code must stay -3");

/* fs2_* returns 0 or -1. Map -1 to FS_CTL_UNSUPPORTED rather than NOENT: the
 * call was served and failed, so the dispatcher must not fall through to
 * another backend and retry a write somewhere else. */
static int map(int r){return r?FS_CTL_UNSUPPORTED:FS_CTL_OK;}

static int t2_mount(FsMount*m,int disk,u64 base,u64 sectors){
 (void)m;(void)disk;(void)base;(void)sectors;
 return fs2_mount()?FS_CTL_IO:FS_CTL_OK;
}
static void t2_umount(FsMount*m){(void)m;}
static u32 t2_caps(FsMount*m){(void)m;
 return FS_CAP_READ|FS_CAP_WRITE|FS_CAP_DIRS|FS_CAP_SNAPSHOT|
        FS_CAP_ACCOUNTS|FS_CAP_ENCRYPTION|FS_CAP_INSTALL|FS_CAP_FOREIGN;
}
static int t2_stat(FsMount*m,const char*p,Dirent*out){(void)m;return map(fs2_stat(p,out));}
/* fs2_list returns a count on success and -1 on failure, so the count passes
 * through untouched: callers rely on it and 0 is a valid answer. */
static int t2_list(FsMount*m,const char*p,Dirent*out,int cap,int skip){
 (void)m;int n=fs2_list(p,out,cap,skip);return n<0?FS_CTL_UNSUPPORTED:n;}
static int t2_create(FsMount*m,const char*p,int dir){(void)m;return map(fs2_create(p,dir));}
static int t2_remove(FsMount*m,const char*p,unsigned f){(void)m;return map(fs2_remove(p,f));}
static int t2_move(FsMount*m,const char*a,const char*b){(void)m;return map(fs2_move(a,b));}
static int t2_touch(FsMount*m,const char*p){(void)m;return map(fs2_touch(p));}
/* The contract carries an opaque handle; the kernel's Process* passes through
 * unchanged. This cast is the only place the two names meet. */
#define P(p) ((Process*)(p))
static int t2_open(FsMount*m,struct fsproc*p,const char*path,int w){(void)m;return map(fs2_open(P(p),path,w));}
static int t2_close(FsMount*m,struct fsproc*p,int fd){(void)m;return map(fs2_close(P(p),fd));}
/* read and write return byte counts: pass them through, do not map. */
static int t2_read(FsMount*m,struct fsproc*p,int fd,void*b,int n){(void)m;return fs2_read(P(p),fd,b,n);}
static int t2_write(FsMount*m,struct fsproc*p,int fd,const void*b,int n){(void)m;return fs2_write(P(p),fd,b,n);}
static int t2_seek(FsMount*m,struct fsproc*p,int fd,u64 off){(void)m;return map(fs2_seek(P(p),fd,off));}
static i64 t2_write_at(FsMount*m,struct fsproc*p,int fd,u64 off,const void*b,size_t n){
 (void)m;return fs2_write_at(P(p),fd,off,b,n);}
static int t2_account(FsMount*m,int slot,void*b,int w){(void)m;return map(fs2_account(slot,b,w));}
static int t2_prefs(FsMount*m){(void)m;return map(fs2_prefs());}
static int t2_snap_create(FsMount*m,const char*n){(void)m;return map(fs2_snap_create(n));}
static int t2_snap_list(FsMount*m,void*o,int c){(void)m;return map(fs2_snap_list(o,c));}
static int t2_snap_page(FsMount*m,void*o,int c,int s){(void)m;return map(fs2_snap_page(o,c,s));}
static int t2_snap_restore(FsMount*m,const char*n){(void)m;return map(fs2_snap_restore(n));}
static int t2_snap_delete(FsMount*m,const char*n){(void)m;return map(fs2_snap_delete(n));}
static int t2_snap_verify(FsMount*m,const char*n){(void)m;return map(fs2_snap_verify(n));}
static int t2_info(FsMount*m,FsInfo*o){(void)m;return map(fs2_info(o));}
static int t2_enc(FsMount*m,int op,const char*pw,EncInfo*o){(void)m;return map(fs2_enc(op,pw,o));}

static const FsBackend tmcbfs2_backend={
 .name="tmcbfs2",
 .mount=t2_mount,.umount=t2_umount,.capabilities=t2_caps,
 .stat=t2_stat,.list=t2_list,
 .create=t2_create,.remove=t2_remove,.move=t2_move,.touch=t2_touch,
 .open=t2_open,.close=t2_close,.read=t2_read,.write=t2_write,.seek=t2_seek,
 .write_at=t2_write_at,
 .account=t2_account,.prefs=t2_prefs,
 .snap_create=t2_snap_create,.snap_list=t2_snap_list,.snap_page=t2_snap_page,
 .snap_restore=t2_snap_restore,.snap_delete=t2_snap_delete,.snap_verify=t2_snap_verify,
 .info=t2_info,.enc=t2_enc,
};

static FsMount tmcbfs2_mount={.ops=&tmcbfs2_backend,.capabilities=0};

int fs_tmcbfs2_register(void){
 tmcbfs2_mount.capabilities=t2_caps(&tmcbfs2_mount);
 return fsctl_register(&tmcbfs2_mount);
}
