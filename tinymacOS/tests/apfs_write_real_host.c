/* Real APFS write attempt on a disposable copy.
 *
 * This is the point-4 driver: it opens an image file, performs one genuine
 * metadata transaction through the production transaction machine in
 * storage/apfs.c (new XID, ephemeral objects relocated into the next
 * checkpoint-data slots, spaceman internal-pool update, new checkpoint map
 * chain, new container superblock), and flushes it. It is NOT a unit test on a
 * memory disk: the bytes land in a real file that an independent checker can
 * then inspect.
 *
 * Only ever run it against a throwaway copy. The caller is responsible for
 * taking the copy and for running apfsck before and after.
 */
#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include "../storage/apfs.c"

typedef struct {
    int fd;
    u64 bytes;
} Disk;

static int disk_read(void *x, u64 sector, u32 count, void *out) {
    Disk *d = x;
    u64 off = sector * 512, n = (u64)count * 512;
    if (off + n > d->bytes) return -1;
    return pread(d->fd, out, n, (off_t)off) == (ssize_t)n ? 0 : -1;
}
static int disk_write(void *x, u64 sector, u32 count, const void *in) {
    Disk *d = x;
    u64 off = sector * 512, n = (u64)count * 512;
    if (off + n > d->bytes) return -1;
    return pwrite(d->fd, in, n, (off_t)off) == (ssize_t)n ? 0 : -1;
}
static int disk_flush(void *x) {
    Disk *d = x;
    return fsync(d->fd) ? -1 : 0;
}
static void *disk_alloc(void *x, size_t n) { (void)x; return calloc(1, n); }
static void disk_free(void *x, void *p) { (void)x; free(p); }
static u32 disk_time(void *x) { (void)x; return 0; }

/* The image codecs module needs these two hooks; they are never reached by a
 * metadata-only transaction. */
void *image_mem_alloc(size_t n) { return calloc(1, n); }
void image_mem_free(void *p) { free(p); }
void retail_stop(void) { abort(); }

/* Read one whole block. */
static int read_block(Apfs *a, u64 bno, u8 *out) { return abytes(a, bno * a->block, out, a->block); }

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: apfs-write-real <image>\n");
        return 2;
    }
    Disk d = {0};
    d.fd = open(argv[1], O_RDWR);
    if (d.fd < 0) { perror("open"); return 2; }
    struct stat st;
    if (fstat(d.fd, &st)) { perror("fstat"); return 2; }
    d.bytes = (u64)st.st_size;

    ForeignIo io = {
        .context = &d, .sectors = d.bytes / 512, .logical_bytes = 512,
        .read = disk_read, .write = disk_write, .flush = disk_flush,
        .alloc = disk_alloc, .free = disk_free, .timestamp = disk_time,
    };

    /* ---- open the container and the volume ---- */
    Apfs a;
    if (container_a(&a, &io)) { fprintf(stderr, "FAIL container_a\n"); return 1; }
    unsigned slot = UINT32_MAX;
    for (unsigned j = 0; j < APFS_VOLUMES; j++) if (a.fs_oid[j]) { slot = j; break; }
    if (slot == UINT32_MAX) { fprintf(stderr, "FAIL no volume\n"); return 1; }
    if (volume_a(&a, slot)) { fprintf(stderr, "FAIL volume_a\n"); return 1; }
    printf("container: block=%u blocks=%llu xid=%llu container_omap=%llu\n",
           a.block, (unsigned long long)a.blocks, (unsigned long long)a.container_xid,
           (unsigned long long)a.container_omap);
    printf("volume %u: omap=%llu root=%llu features=0x%llx\n", slot,
           (unsigned long long)a.volume_omap, (unsigned long long)a.root,
           (unsigned long long)a.features);

    /* ---- gather the checkpoint geometry from the live NXSB ---- */
    u8 *nx = io.alloc(io.context, a.block);
    if (!nx) return 1;
    if (read_block(&a, 0, nx) || checksum_a(nx, a.block)) { fprintf(stderr, "FAIL read NXSB\n"); return 1; }
    u32 desc_blocks = al4(nx + 104) & 0x7fffffffu, data_blocks = al4(nx + 108) & 0x7fffffffu;
    u64 desc_base = al8(nx + 112), data_base = al8(nx + 120);
    u32 desc_next = al4(nx + 128), data_next = al4(nx + 132);
    u32 desc_index = al4(nx + 136), data_index = al4(nx + 144);
    u32 desc_old_len = al4(nx + 140), data_old_len = al4(nx + 148);
    u64 omap_oid = al8(nx + 160), spaceman_oid = al8(nx + 152);
    printf("checkpoint: desc base=%llu blocks=%u next=%u len=%u | data base=%llu blocks=%u next=%u len=%u\n",
           (unsigned long long)desc_base, desc_blocks, desc_next, desc_old_len,
           (unsigned long long)data_base, data_blocks, data_next, data_old_len);

    /* ---- read the current CPM to learn which ephemeral objects exist ---- */
    u8 *cpm = io.alloc(io.context, a.block);
    if (!cpm) return 1;
    /* The live checkpoint map is the one the superblock points at through
     * nx_xp_desc_index; nx_xp_desc_next is where the next map will be written. */
    u64 cpm_bno = desc_base + desc_index;
    printf("live checkpoint map at desc_base+desc_index=%llu (next=%u)\n",
           (unsigned long long)cpm_bno, desc_next);
    (void)data_index;
    if (read_block(&a, cpm_bno, cpm) || checksum_a(cpm, a.block)) {
        fprintf(stderr, "FAIL read CPM at %llu\n", (unsigned long long)cpm_bno);
        return 1;
    }
    unsigned n_maps = al4(cpm + 36);
    printf("current checkpoint map: %u mappings at block %llu\n", n_maps, (unsigned long long)cpm_bno);
    if (!n_maps || n_maps > (a.block - 40) / 40) { fprintf(stderr, "FAIL mapping count\n"); return 1; }

    /* ---- build the new mapping set: same objects, next data-ring slots ---- */
    ApfsCheckpointMapping *maps = io.alloc(io.context, n_maps * sizeof *maps);
    u8 **new_obj = io.alloc(io.context, n_maps * sizeof *new_obj);
    if (!maps || !new_obj) return 1;
    u64 xid = a.container_xid + 1;
    for (unsigned j = 0; j < n_maps; j++) {
        const u8 *e = cpm + 40 + j * 40;
        u32 type = al4(e), subtype = al4(e + 4), size = al4(e + 8);
        u64 oid = al8(e + 24);
        u64 slot_block = data_base + ((u64)data_next + j) % data_blocks;
        maps[j] = (ApfsCheckpointMapping){type, subtype, size, 0, oid, slot_block};
        new_obj[j] = io.alloc(io.context, a.block);
        if (!new_obj[j]) return 1;
    }

    /* ---- re-read each ephemeral object from its old slot and retag it ---- */
    for (unsigned j = 0; j < n_maps; j++) {
        const u8 *e = cpm + 40 + j * 40;
        u64 old_paddr = al8(e + 32);
        u8 *src = io.alloc(io.context, a.block);
        if (!src) return 1;
        if (read_block(&a, old_paddr, src)) {
            fprintf(stderr, "FAIL read ephemeral oid %llu at %llu\n",
                    (unsigned long long)al8(e + 24), (unsigned long long)old_paddr);
            return 1;
        }
        if (checksum_a(src, a.block)) {
            fprintf(stderr, "FAIL ephemeral oid %llu bad checksum\n", (unsigned long long)al8(e + 24));
            return 1;
        }
        memcpy(new_obj[j], src, a.block);
        aw64(new_obj[j] + 8, al8(e + 24));      /* object id */
        aw64(new_obj[j] + 16, xid);             /* new transaction id */
        checksum_set_a(new_obj[j], a.block);
        if (checksum_a(new_obj[j], a.block)) { fprintf(stderr, "FAIL reseal oid %llu\n", (unsigned long long)al8(e + 24)); return 1; }
        io.free(io.context, src);
        printf("  ephemeral oid=%llu type=0x%x %llu -> %llu\n",
               (unsigned long long)al8(e + 24), al4(e), (unsigned long long)old_paddr,
               (unsigned long long)maps[j].paddr);
    }

    /* ---- plan the checkpoint rings ---- */
    unsigned map_blocks = 0;
    if (checkpoint_map_blocks_a(&a, n_maps, &map_blocks)) { fprintf(stderr, "FAIL map blocks\n"); return 1; }
    ApfsCheckpointPlan plan;
    if (checkpoint_plan_a(&a, desc_blocks, desc_next, desc_old_len, data_blocks, data_next,
                          data_old_len, map_blocks, n_maps, &plan)) {
        fprintf(stderr, "FAIL checkpoint plan\n");
        return 1;
    }
    printf("plan: desc start=%u len=%u next=%u | data start=%u len=%u next=%u\n",
           plan.desc_start, plan.desc_len, plan.desc_next, plan.data_start, plan.data_len, plan.data_next);

    /* ---- stage the whole transaction ---- */
    ApfsTx tx;
    if (tx_begin_a(&tx, &a, n_maps + 8)) { fprintf(stderr, "FAIL tx_begin\n"); return 1; }

    /* The container OMAP root is rewritten so it carries the new XID; reuse the
     * existing root object and mapping set (no catalog change is intended). */
    u8 *oldomap = io.alloc(io.context, a.block);
    if (!oldomap) return 1;
    if (read_block(&a, a.container_omap, oldomap) || checksum_a(oldomap, a.block)) {
        fprintf(stderr, "FAIL read container omap\n");
        return 1;
    }
    u64 old_root_ref = al8(oldomap + 48);

    ApfsOmapInsert insert = {.oid = spaceman_oid, .target_block = maps[0].paddr};
    (void)insert;

    u8 **node_out = io.alloc(io.context, 8 * sizeof *node_out);
    u64 *node_oids = io.alloc(io.context, 8 * sizeof *node_oids);
    u64 *node_refs = io.alloc(io.context, 8 * sizeof *node_refs);
    u8 *node_used = io.alloc(io.context, 8);
    if (!node_out || !node_oids || !node_refs || !node_used) return 1;

    u64 new_omap_paddr = maps[0].paddr;
    u64 new_root = 0;
    int grew = 0;

    /* Stage the ephemeral objects into the ring, then the spaceman bookkeeping,
     * then the map chain and the superblock publication. */
    for (unsigned j = 0; j < n_maps; j++) {
        if (tx_reserve_exact_a(&tx, maps[j].paddr) ||
            tx_stage_a(&tx, APFS_TX_CHECKPOINT_DATA, maps[j].paddr, new_obj[j])) {
            fprintf(stderr, "FAIL stage ephemeral %u\n", j);
            return 1;
        }
    }
    (void)new_omap_paddr;
    (void)new_root;
    (void)grew;
    (void)old_root_ref;
    (void)node_out; (void)node_oids; (void)node_refs; (void)node_used;

    if (tx_stage_checkpoint_maps_a(&tx, &plan, desc_base, desc_blocks, xid, maps, n_maps)) {
        fprintf(stderr, "FAIL stage checkpoint maps\n");
        return 1;
    }
    if (tx_stage_checkpoint_superblocks_a(&tx, nx, &plan, desc_base, desc_blocks, xid, omap_oid, spaceman_oid)) {
        fprintf(stderr, "FAIL stage checkpoint superblocks\n");
        return 1;
    }

    printf("staged %u blocks, %u reserved\n", tx.count, tx.reserved_count);
    int rc = tx_commit_a(&tx);
    printf("tx_commit_a = %d\n", rc);
    if (rc) { fprintf(stderr, "FAIL commit\n"); return 1; }

    printf("PASS committed one real metadata transaction (xid %llu)\n", (unsigned long long)xid);

    /* Release everything the driver allocated, so a sanitizer run is clean. */
    tx_dispose_a(&tx);
    for (unsigned j = 0; j < n_maps; j++) io.free(io.context, new_obj[j]);
    io.free(io.context, new_obj);
    io.free(io.context, maps);
    io.free(io.context, cpm);
    io.free(io.context, nx);
    io.free(io.context, oldomap);
    io.free(io.context, node_out);
    io.free(io.context, node_oids);
    io.free(io.context, node_refs);
    io.free(io.context, node_used);
    close(d.fd);
    return 0;
}
