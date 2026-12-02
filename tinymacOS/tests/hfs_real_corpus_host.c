/* Read-only reader check against the NPS HFS Journal Test volume.
 * Expected files/hashes are independently recorded by Digital Corpora DFXML. */
#define _FILE_OFFSET_BITS 64
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "foreign_volume.h"

void *image_mem_alloc(size_t n) { return calloc(1, n); }
void image_mem_free(void *p) { free(p); }
void retail_stop(void) { abort(); }

static int fd;
static u64 image_bytes;
static void *allocate(void *ctx, size_t n) { (void)ctx; return calloc(1, n); }
static void release(void *ctx, void *p) { (void)ctx; free(p); }
static int read_blocks(void *ctx, u64 at, u32 count, void *out) {
    (void)ctx;
    if (at > image_bytes / 512 || count > image_bytes / 512 - at) return -1;
    size_t n = (size_t)count * 512;
    return pread(fd, out, n, (off_t)at * 512) == (ssize_t)n ? 0 : -1;
}
static void save_file(ForeignIo *io, const char *name, const char *output,
                      u64 expected_size) {
    ForeignEntry entry;
    assert(hfs_volume_stat(io, name, &entry) == 0);
    assert(entry.ro && !entry.dir && entry.size == expected_size);
    FILE *out = fopen(output, "wb");
    assert(out);
    unsigned char buffer[512];
    u64 offset = 0;
    while (offset < expected_size) {
        size_t amount = expected_size - offset < sizeof buffer
                      ? (size_t)(expected_size - offset) : sizeof buffer;
        i64 got = hfs_volume_read(io, name, offset, buffer, amount);
        assert(got == (i64)amount);
        assert(fwrite(buffer, 1, amount, out) == amount);
        offset += amount;
    }
    assert(fclose(out) == 0);
}
int main(int argc, char **argv) {
    assert(argc == 3);
    fd = open(argv[1], O_RDONLY);
    assert(fd >= 0);
    struct stat st;
    assert(fstat(fd, &st) == 0 && st.st_size == 10485760);
    image_bytes = (u64)st.st_size;
    ForeignIo io = {
        .sectors = image_bytes / 512,
        .logical_bytes = 512,
        .read = read_blocks,
        .write = NULL,
        .alloc = allocate,
        .free = release,
    };
    ForeignEntry entries[8];
    int count = hfs_volume_list(&io, "/", entries, 8, 0);
    const char *expected[] = {
        ".fseventsd", ".journal", ".journal_info_block", ".Trashes",
        "file1.txt", "file2.txt"
    };
    assert(count == 6);
    for (unsigned i = 0; i < 6; ++i) {
        int found = 0;
        for (int j = 0; j < count; ++j) {
            if (!strcmp(entries[j].name, expected[i])) {
                assert(entries[j].ro);
                found = 1;
                break;
            }
        }
        assert(found);
    }
    char path[1024];
    snprintf(path, sizeof path, "%s/file1.txt", argv[2]);
    save_file(&io, "/file1.txt", path, 28);
    snprintf(path, sizeof path, "%s/file2.txt", argv[2]);
    save_file(&io, "/file2.txt", path, 23);
    assert(close(fd) == 0);
    puts("PASS NPS HFSJ authentic macOS-generated HFS+ reader corpus; namespace and file streams read-only");
    return 0;
}
