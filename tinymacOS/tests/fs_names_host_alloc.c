/* Host allocator for storage/fs_names.c.
 *
 * fs_names.c takes its allocator through fs_name_alloc/fs_name_free so the APFS
 * name rules can be tested without a kernel heap. In the kernel these come from
 * storage/fs_names_kernel.c; on a host they are just malloc and free.
 */
#include <stdlib.h>
void *fs_name_alloc(size_t n) { return malloc(n); }
void fs_name_free(void *p) { free(p); }
