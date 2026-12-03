/* Virtual object-ID allocation on a real container.
 *
 * The claim tested here is narrow and checkable: a transaction that publishes a
 * new superblock can raise nx_next_oid, and the raised value survives
 * independent checking. If this cannot be done, no CRUD operation can be
 * composed, because every COW node needs an ID no other node has used.
 *
 * Runs inside storage/apfs.c so it sees the static helpers, exactly like the
 * other APFS generators in this directory. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../storage/apfs.c"

/* The generated codec objects call these; this harness needs no budget. */
void *image_mem_alloc(size_t n){return calloc(1,n);}
void image_mem_free(void*p){free(p);}
void retail_stop(void){abort();}

static int fd;
static int io_read(void*x,u64 at,u32 n,void*p){(void)x;return pread(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_write(void*x,u64 at,u32 n,const void*p){(void)x;return pwrite(fd,p,(size_t)n*512,(off_t)at*512)!=(ssize_t)((size_t)n*512);}
static int io_flush(void*x){(void)x;return fsync(fd);}
static void*io_alloc(void*x,size_t n){(void)x;return malloc(n);}
static void io_free(void*x,void*p){(void)x;free(p);}

int main(int argc,char**argv){
    assert(argc==2);
    fd=open(argv[1],O_RDWR);assert(fd>=0);
    struct stat st;assert(!fstat(fd,&st));
    ForeignIo io={.sectors=(u64)st.st_size/512,.logical_bytes=512,
                  .read=io_read,.write=io_write,.flush=io_flush,.alloc=io_alloc,.free=io_free};
    Apfs a;assert(!container_a(&a,&io));
    unsigned slot=UINT32_MAX;for(unsigned j=0;j<APFS_VOLUMES;j++)if(a.fs_oid[j]){slot=j;break;}
    assert(slot!=UINT32_MAX);assert(!volume_a(&a,slot));

    u8*nx=io.alloc(io.context,a.block);assert(nx);
    assert(!abytes(&a,0,nx,a.block)&&!checksum_a(nx,a.block));
    u64 before=al8(nx+88);assert(before);
    printf("nx+0x58=%llu\n",(unsigned long long)al8(nx+88));

    /* both object maps, through their container mappings */
    u8*comap=io.alloc(io.context,a.block),*vomap=io.alloc(io.context,a.block);
    assert(comap&&vomap);
    u64 cp=a.container_omap,vp=0;
    assert(cp&&!abytes(&a,cp*(u64)a.block,comap,a.block)&&!checksum_a(comap,a.block));
    /* volume_a() has already resolved the APSB and the volume OMAP. */
    assert(a.volume_omap);
    assert(!abytes(&a,a.volume_omap*(u64)a.block,vomap,a.block)&&!checksum_a(vomap,a.block));

    printf("comap=%llu(v+0x30=%llu) vomap=%llu(v+0x30=%llu)\n",
      (unsigned long long)a.container_omap,(unsigned long long)al8(comap+0x30),
      (unsigned long long)a.volume_omap,(unsigned long long)al8(vomap+0x30));
    OidCursor cur;assert(!oid_cursor_begin_a(&a,nx,comap,vomap,&cur));
    printf("ceiling before: nx_next_oid=%llu cursor=%llu\n",
           (unsigned long long)before,(unsigned long long)cur.next);
    assert(cur.next>=before);

    /* Take a run of IDs, then publish the raised ceiling in a real NXSB. */
    u64 ids[8];assert(!oid_take_a(&cur,8,ids));
    assert(ids[0]==cur.next-8&&ids[7]==cur.next-1);
    for(unsigned j=1;j<8;j++)assert(ids[j]==ids[j-1]+1);

    /* Advance the ceiling on a copy of the live superblock and check it
     * independently of this file's own reader. */
    u8*grown=io.alloc(io.context,a.block);assert(grown);
    memcpy(grown,nx,a.block);
    /* Deliberately NOT advancing nx_xid: a superblock with a newer transaction
     * id must also point at a newer checkpoint (that is what the real publisher
     * stages), and claiming a new xid without moving the checkpoint is exactly
     * the inconsistency apfsck reports. This test is about the object-ID
     * ceiling, so it keeps the xid and changes only that field. */
    assert(!oid_publish_into_a(&a,grown,cur.next));
    assert(al8(grown+88)==cur.next);
    /* A ceiling that would move backwards is refused. */
    assert(oid_publish_into_a(&a,grown,cur.next-1)<0);
    /* ...and one past the addressable range too. */
    assert(oid_publish_into_a(&a,grown,APFS_ID_MASK+1)<0);
    /* A container keeps two mirrored superblocks, and apfsck rejects the image
     * if they disagree about the transaction state ("not unmounted cleanly").
     * The production publisher stages both; this test must do the same or it
     * would be validating a container no checker accepts. */
    u64 second=0;
    for(u64 b=1;b<a.blocks;b++){
        u8*probe=io.alloc(io.context,a.block);assert(probe);
        if(!abytes(&a,b*(u64)a.block,probe,a.block)&&!memcmp(probe+32,"NXSB",4)&&b!=0){second=b;io.free(io.context,probe);break;}
        io.free(io.context,probe);
    }
    assert(second);
    u8*twin=io.alloc(io.context,a.block);assert(twin);
    memcpy(twin,grown,a.block);
    assert(!io_write(io.context,0,8,grown));
    assert(!io_write(io.context,second*8,8,twin));
    assert(!io_flush(io.context));
    printf("mirrored superblock at block %llu\n",(unsigned long long)second);
    printf("ceiling after: %llu\n",(unsigned long long)cur.next);
    printf("PASS raised nx_next_oid by 8 without reusing an ID\n");
    io.free(io.context,nx);io.free(io.context,comap);io.free(io.context,vomap);io.free(io.context,grown);io.free(io.context,twin);
    close(fd);
    return 0;
}
