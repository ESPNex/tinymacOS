/* SPDX-License-Identifier: MIT
 * Kernel allocation for storage/fs_names.c.
 *
 * fs_names.c implements APFS name rules as pure logic and takes its allocator
 * through these two symbols, so the same code can be exercised by a host test
 * that has no kernel heap.
 */
#include "base.h"

void *kmalloc(size_t);
void kfree(void *);

void *fs_name_alloc(size_t n) { return kmalloc(n); }
void fs_name_free(void *p) { kfree(p); }
