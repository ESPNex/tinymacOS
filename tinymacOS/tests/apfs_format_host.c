/* Host driver: format an APFS container into a file using the in-tree formatter.
 * Usage: apfs_format_host <image> [label]
 * Creates/truncates the file, so it only ever runs on a path the caller named.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

#include "foreign_volume.h"

#define IMG_BYTES (8u * 1024u * 1024u)

static void *h_alloc(void *c, size_t n){ (void)c; return calloc(1, n); }
static void  h_free(void *c, void *p){ (void)c; free(p); }

typedef struct { int fd; } HostIo;

static int h_read(void *c, u64 at, u32 n, void *p){
    HostIo *h = c;
    if (pread(h->fd, p, (size_t)n * 512u, (off_t)at * 512u) != (ssize_t)n * 512) return -1;
    return 0;
}
static int h_write(void *c, u64 at, u32 n, const void *p){
    HostIo *h = c;
    if (pwrite(h->fd, p, (size_t)n * 512u, (off_t)at * 512u) != (ssize_t)n * 512) return -1;
    return 0;
}
static int h_flush(void *c){ HostIo *h = c; return fsync(h->fd); }
static u32 h_ts(void *c){ (void)c; return 0; }

int apfs_format_volume(ForeignIo*, const char*);
void retail_stop(const char*, ...) {}

int main(int argc, char **argv){
    if (argc < 2 || argc > 3) { fprintf(stderr, "usage: %s <image> [label]\n", argv[0]); return 2; }
    const char *label = argc == 3 ? argv[2] : "Tiny APFS";
    HostIo h = { open(argv[1], O_RDWR | O_CREAT | O_TRUNC, 0644) };
    if (h.fd < 0) { perror("open"); return 1; }
    if (ftruncate(h.fd, IMG_BYTES)) { perror("ftruncate"); return 1; }

    ForeignIo io = {
        .context = &h, .sectors = IMG_BYTES / 512, .logical_bytes = 512,
        .read = h_read, .write = h_write, .flush = h_flush,
        .alloc = h_alloc, .free = h_free, .timestamp = h_ts,
    };

    int r = apfs_format_volume(&io, label);
    printf("apfs_format_volume = %d\n", r);
    if (close(h.fd)) perror("close");
    return r == FOREIGN_OK ? 0 : 1;
}
