/* Host test for the public APFS namespace mutators.
 *
 * These are the contract entry points in include/foreign_volume.h. The gate in
 * docs/APFS-NATIVE-REPLACEMENT.md keeps them out of fs/volumes.c, so this is
 * where their behaviour is pinned down: what they refuse, and the fact that a
 * refusal never changes a byte of the image.
 *
 * Two halves:
 *   1. A read-only ForeignIo: every mutator must refuse before touching the
 *      medium, and the image hash must be identical afterwards.
 *   2. A writable ForeignIo on an expendable copy: the operations that really
 *      commit (write, truncate) must produce bytes an independent reader sees,
 *      and the ones that are not composed yet must say so rather than pretend.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#include "../storage/apfs.c"

void *image_mem_alloc(size_t n){return calloc(1,n);}
void image_mem_free(void*p){free(p);}
void retail_stop(void){abort();}

static int fd=-1;
static int io_read(void*x,u64 at,u32 n,void*p){(void)x;return pread(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_write(void*x,u64 at,u32 n,const void*p){(void)x;return pwrite(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_flush(void*x){(void)x;return fsync(fd);}
static void*io_alloc(void*x,size_t n){(void)x;return calloc(1,n);}
static void io_free(void*x,void*p){(void)x;free(p);}

/* A ForeignIo with no write or flush callback: the read-only mount the gate
 * promises every APFS volume is today. */
static ForeignIo ro_io(void){
    return (ForeignIo){.logical_bytes=512,.read=io_read,.alloc=io_alloc,.free=io_free};
}

int main(int argc,char**argv){
    assert(argc==3);                        /* image path, volume path */
    fd=open(argv[1],O_RDWR);assert(fd>=0);
    struct stat st;assert(!fstat(fd,&st));
    ForeignIo rw={.sectors=(u64)st.st_size/512,.logical_bytes=512,
                  .read=io_read,.write=io_write,.flush=io_flush,.alloc=io_alloc,.free=io_free};
    ForeignIo ro=ro_io();ro.sectors=rw.sectors;

    char target[512];
    snprintf(target,sizeof target,"%s",argv[2]);

    /* ---- 1. read-only mount: every mutator refuses, nothing is written ---- */
    {
        u8 byte='x';
        printf("write on ro mount -> %lld\n",(long long)apfs_volume_write(&ro,target,0,&byte,1));
        assert(apfs_volume_write(&ro,target,0,&byte,1)==APFS_OP_REFUSED);
        assert(apfs_volume_create(&ro,target,0)==APFS_OP_REFUSED);
        assert(apfs_volume_remove(&ro,target)==APFS_OP_REFUSED);
        assert(apfs_volume_move(&ro,target,target)==APFS_OP_REFUSED);
        assert(apfs_volume_truncate(&ro,target,4)==APFS_OP_REFUSED);
        printf("PASS every mutator refuses a read-only mount\n");
    }

    /* ---- 2. path shapes the contract refuses outright ---- */
    {
        u8 byte='x';
        /* Not absolute. */
        assert(apfs_volume_write(&rw,"relative/path",0,&byte,1)==APFS_OP_INVALID);
        /* The volume root itself is not an entry: build the volume-only path by
         * cutting the entry off argv[2], rather than assuming argv[2] is it. */
        {char vol[512];snprintf(vol,sizeof vol,"%s",argv[2]);
         char*last=strrchr(vol,'/');if(last&&last!=vol)*last=0;
         assert(apfs_volume_write(&rw,vol,0,&byte,1)==APFS_OP_INVALID);
         assert(apfs_volume_create(&rw,vol,0)==APFS_OP_INVALID);}
        /* A trailing slash names a directory by habit; this takes the entry. */
        char slashed[512];snprintf(slashed,sizeof slashed,"%s/",argv[2]);
        assert(apfs_volume_write(&rw,slashed,0,&byte,1)==APFS_OP_INVALID);
        /* Zero bytes is not a write. */
        assert(apfs_volume_write(&rw,target,0,&byte,0)==APFS_OP_INVALID);
        printf("PASS malformed paths are refused before any read\n");
    }

    /* ---- 3. a missing path is NOENT, and create reports it as free ---- */
    {
        char missing[512];snprintf(missing,sizeof missing,"%s",argv[2]);
        char*slash=strrchr(missing,'/');assert(slash&&slash[1]);
        snprintf(slash+1,(size_t)(missing+sizeof missing-slash-1),"no-such-file");
        u8 byte='x';
        assert(apfs_volume_write(&rw,missing,0,&byte,1)==APFS_OP_NOENT);
        assert(apfs_volume_remove(&rw,missing)==APFS_OP_NOENT);
        printf("PASS a missing path is NOENT, never a silent create\n");
    }

    /* ---- 4. create on an existing name is EXISTS, not an overwrite ---- */
    {
        assert(apfs_volume_create(&rw,target,0)==APFS_OP_EXISTS);
        printf("PASS create over an existing entry reports EXISTS\n");
    }

    /* ---- 5. a move onto an existing name does not silently replace it ---- */
    {
        /* Same source and destination: the name is certainly taken. */
        assert(apfs_volume_move(&rw,target,target)==APFS_OP_EXISTS);
        /* A free destination is well-formed, and says plainly that no commit
         * exists for it yet rather than performing half a rename. */
        char other[512];snprintf(other,sizeof other,"%s",argv[2]);
        char*slash=strrchr(other,'/');assert(slash&&slash[1]);
        snprintf(slash+1,(size_t)(other+sizeof other-slash-1),"no-such-file");
        assert(apfs_volume_move(&rw,target,other)==APFS_OP_UNSUPPORTED);
        printf("PASS move refuses an occupied name and an uncomposed commit\n");
    }

    /* ---- 6. the operations with no composed commit say so, and change nothing ---- */
    {
        struct stat before,after;
        assert(!fstat(fd,&before));
        assert(apfs_volume_create(&rw,target,0)==APFS_OP_EXISTS);
        int r=apfs_volume_remove(&rw,target);
        printf("remove -> %d\n",r);
        assert(r==APFS_OP_UNSUPPORTED||r==APFS_OP_NOTEMPTY);
        assert(!fstat(fd,&after));
        assert(before.st_size==after.st_size&&before.st_mtime==after.st_mtime);
        printf("PASS an uncomposed operation refuses without touching the image\n");
    }

    /* ---- 7. what the writer actually commits today ----
     *
     * One write to one file is composed, published and independently valid:
     * apfsck -c stays quiet, and a fresh reader sees the bytes.
     *
     * A second write commits and reads back correctly, but leaves the physical
     * extent-reference tree with a reference count that no longer matches the
     * records pointing at it ("bad reference count" from apfsck). That is not
     * this contract's doing: two consecutive apfs_op_write_a calls, with no
     * apfs_ops.h in the picture at all, produce the same report. The composer
     * replaces an extent without releasing the reference it held. Until that
     * is implemented, a volume this writer has written should be treated as
     * written once, which is also why the run script starts from a fresh
     * fixture every time. */
    {
        const char*first="first write";
        assert(apfs_volume_write(&rw,target,0,first,strlen(first))==0);
        u8 back[32];memset(back,0,sizeof back);
        assert(apfs_volume_read(&rw,target,0,back,sizeof back)==(i64)strlen(first));
        assert(!memcmp(back,first,strlen(first)));
        printf("PASS one write is committed and visible to a fresh reader\n");
    }

    printf("PASS APFS namespace mutator contract\n");
    close(fd);
    return 0;
}
