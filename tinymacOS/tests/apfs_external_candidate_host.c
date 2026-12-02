/* Read-only volume enumeration probe for the external sheng APFS candidate.
 * The image and its license are not bundled; the caller supplies a pinned copy. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "foreign_volume.h"

static int fd;
static u64 image_bytes;
static long outstanding;
void *image_mem_alloc(size_t n) {
    void *p = calloc(1, n);
    if (p) ++outstanding;
    return p;
}
void image_mem_free(void *p) {
    if (p) { assert(outstanding > 0); --outstanding; free(p); }
}
void retail_stop(void) { abort(); }
static void *allocate(void *ctx, size_t n) { (void)ctx; return image_mem_alloc(n); }
static void release(void *ctx, void *p) { (void)ctx; image_mem_free(p); }
static int read_blocks(void *ctx, u64 at, u32 count, void *out) {
    (void)ctx;
    if (at > image_bytes / 512 || count > image_bytes / 512 - at) return -1;
    size_t bytes = (size_t)count * 512;
    return pread(fd, out, bytes, (off_t)at * 512) == (ssize_t)bytes ? 0 : -1;
}
int main(int argc, char **argv) {
    assert(argc == 2);
    fd = open(argv[1], O_RDONLY);
    assert(fd >= 0);
    struct stat st;
    assert(fstat(fd, &st) == 0 && st.st_size == 4294967296LL);
    image_bytes = (u64)st.st_size;
    ForeignIo io = {
        .sectors = image_bytes / 512,
        .logical_bytes = 512,
        .read = read_blocks,
        .write = NULL,
        .alloc = allocate,
        .free = release,
    };
    assert(apfs_volume_validate(&io) == 0);
    assert(outstanding == 0);
    ForeignEntry entries[8];
    assert(apfs_volume_list(&io, "/", entries, 8, 0) == 6);
    const char *expected[] = {"Preboot", "Data", "System", "VM", "Update", "Hardware"};
    for (unsigned i = 0; i < 6; ++i) {
        int found = 0;
        for (unsigned j = 0; j < 6; ++j) {
            if (!strcmp(entries[j].name, expected[i])) {
                assert(entries[j].dir && entries[j].ro);
                found = 1;
                break;
            }
        }
        assert(found);
    }
    assert(outstanding == 0);
    assert(close(fd) == 0);
    puts("PASS external APFS candidate: container validation and six read-only volume roles/names");
    return 0;
}
