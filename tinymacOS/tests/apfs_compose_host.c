/* One APFS write composed from a path, on a disposable copy.
 *
 * The claim under test: apfs_op_write_a() turns "these bytes at this path" into
 * a committed transaction without any caller-supplied block numbers, object
 * IDs, extent plan or checkpoint plan. Before this, every one of those had to
 * be prepared by hand, which is why no CRUD operation could be dispatched.
 *
 * Independent evidence is the shell script around this binary: apfsck -cuw and
 * fsapfsinfo must accept the image before and after, and the file content must
 * be readable afterwards. This file only asserts the operation's own contract.
 */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
/* apfs.c now pulls in apfs_compose.h and apfs_ops.h at its own end, so the
 * composer is already visible here; including it again would be a
 * redeclaration of its enums, not a share of them. */
#include "../storage/apfs.c"

void *image_mem_alloc(size_t n){return calloc(1,n);}
void image_mem_free(void*p){free(p);}
void retail_stop(void){abort();}

static int fd;
static int io_read(void*x,u64 at,u32 n,void*p){(void)x;return pread(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_write(void*x,u64 at,u32 n,const void*p){(void)x;return pwrite(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_flush(void*x){(void)x;return fsync(fd);}
static void*io_alloc(void*x,size_t n){(void)x;return calloc(1,n);}
static void io_free(void*x,void*p){(void)x;free(p);}

/* resolve_a() takes a volume-relative path; the operation takes a full one.
 * This helper bridges them the same way the composer does. */
static int find(Apfs*a,const char*path,AFile*f){
    const char*inner=NULL;int slot=-1;
    if(path_a(a,path,&inner,&slot)||slot<0)return -1;
    return resolve_a(a,inner,f);
}

int main(int argc,char**argv){
    assert(argc==3);                        /* image path, volume path */
    fd=open(argv[1],O_RDWR);assert(fd>=0);
    struct stat st;assert(!fstat(fd,&st));
    ForeignIo io={.sectors=(u64)st.st_size/512,.logical_bytes=512,
                  .read=io_read,.write=io_write,.flush=io_flush,.alloc=io_alloc,.free=io_free};

    /* A write to a path that does not exist must be refused by name and must
     * not touch the container. */
    {Apfs probe;assert(!container_a(&probe,&io));unsigned slot=UINT32_MAX;
     for(unsigned j=0;j<APFS_VOLUMES;j++)if(probe.fs_oid[j]){slot=j;break;}
     assert(slot!=UINT32_MAX);assert(!volume_a(&probe,slot));
     /* The missing-path probe must name a file inside the volume, not a child
      * of the target file: keep the volume prefix and change the last name. */
     char missing[256];snprintf(missing,sizeof missing,"%s",argv[2]);
     char*slash=strrchr(missing,'/');assert(slash&&slash[1]);
     snprintf(slash+1,(size_t)(missing+sizeof missing-slash-1),"no-such-file");
     u8 byte=0x5a;
     {int r=apfs_op_write_a(&probe,missing,0,&byte,1,1);fprintf(stderr,"missing path -> %d\n",r);assert(r==APFS_OP_NOENT);}
    }

    Apfs a;assert(!container_a(&a,&io));
    unsigned slot=UINT32_MAX;
    for(unsigned j=0;j<APFS_VOLUMES;j++)if(a.fs_oid[j]){slot=j;break;}
    assert(slot!=UINT32_MAX);assert(!volume_a(&a,slot));
    printf("volume %s: block=%u xid=%llu root=%llu\n",argv[2],
           a.block,(unsigned long long)a.container_xid,(unsigned long long)a.root);

    /* Read what is there now, so the test can prove the operation changed it. */
    AFile before;assert(!find(&a,argv[2],&before));
    printf("before: id=%llu stream=%llu size=%llu\n",
           (unsigned long long)before.id,(unsigned long long)before.stream,
           (unsigned long long)before.size);

    const char *payload="composed by apfs_op_write_a\n";
    size_t len=strlen(payload);
    int rc=apfs_op_write_a(&a,argv[2],0,payload,len,1234567890ull);
    if(rc!=APFS_OP_OK){fprintf(stderr,"FAIL apfs_op_write_a returned %d\n",rc);return 1;}
    printf("PASS composed and committed one write from a path\n");

    /* Re-open the container from scratch: the write must be visible to a fresh
     * reader, not just to the state left in this process. */
    Apfs fresh;assert(!container_a(&fresh,&io));
    assert(!volume_a(&fresh,slot));
    AFile after;assert(!find(&fresh,argv[2],&after));
    assert(after.id==before.id);
    assert(after.size==(u64)len);
    u8 readback[64];memset(readback,0,sizeof readback);
    assert(stream_read_a(&fresh,after.stream,after.size,0,readback,len)==(i64)len);
    assert(!memcmp(readback,payload,len));
    printf("PASS a fresh reader sees %zu bytes of the new content\n",len);

    assert(apfs_volume_validate(&io)==0);
    printf("PASS volume still validates\n");
    return 0;
}
