/* SPDX-License-Identifier: MIT
 * APFS filename semantics for the native namespace.
 *
 * TMCBFS2 compared names with byte equality and capped them at 47 bytes. APFS
 * does neither, and the difference is visible to every application: two names
 * that differ only in case or only in Unicode normalization are the SAME
 * directory entry, and a name is bounded by 255 UTF-16 code units rather than
 * by a byte count.
 *
 * The Unicode work is not reimplemented here. `apple_unicode.c` already carries
 * pinned Unicode 9.0 normalization and case folding plus APFS's hash22
 * (CRC-32C of normalized UTF-32LE, low 22 bits), verified against APFS
 * behaviour by tests/apple_ro_features_host.c. This module is the policy layer:
 * it decides WHAT to ask, and refuses the inputs APFS refuses.
 *
 * Rules implemented, from Apple's APFS FAQ:
 *   - names are valid UTF-8; invalid UTF-8 is refused, not repaired
 *   - on-disk form preserves both case and normalization
 *   - comparison is normalization-insensitive in every variant
 *   - the default macOS variant is also case-insensitive
 *   - a name is at most 255 UTF-16 code units
 *   - unassigned code points are refused
 */
#include "base.h"
#include "foreign_volume.h"
#include "apple_unicode.h"
#include "fs_names.h"

/* Allocation for the Unicode tables. The kernel supplies kmalloc/kfree; host
 * tests override these names with -D. Declared rather than pulled from
 * kernel/k.h so this module stays compilable outside the kernel: the name rules
 * are pure logic and deserve their own test. */
void *fs_name_alloc(size_t);
void fs_name_free(void *);
static int kstr_eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* apple_name_* need an allocator; neither function reads or writes a medium. */
static void *un_alloc(void *c, size_t n) { (void)c; return fs_name_alloc(n); }
static void  un_free(void *c, void *p)   { (void)c; fs_name_free(p); }

static ForeignIo un_io = {
    .context = 0, .alloc = un_alloc, .free = un_free,
};

/* A stack buffer is not available for ForeignIo: the callbacks take the io
 * struct itself, so one shared zero-I/O instance is enough and is never
 * mutated. */

/* Decode one UTF-8 sequence. Returns 0 on success, -1 on a malformed byte
 * sequence, truncation, or an overlong/surrogate/out-of-range encoding. */
static int decode(const u8 **p, u32 *out) {
    const u8 *s = *p;
    u32 c;
    if (!s[0]) return -1;
    if (s[0] < 0x80) { *out = s[0]; *p = s + 1; return 0; }
    if ((s[0] & 0xE0) == 0xC0) {
        if ((s[1] & 0xC0) != 0x80) return -1;
        c = (u32)(s[0] & 0x1F) << 6 | (s[1] & 0x3F);
        if (c < 0x80) return -1;                        /* overlong */
        *p = s + 2;
    } else if ((s[0] & 0xF0) == 0xE0) {
        if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return -1;
        c = (u32)(s[0] & 0x0F) << 12 | (u32)(s[1] & 0x3F) << 6 | (s[2] & 0x3F);
        if (c < 0x800 || (c >= 0xD800 && c <= 0xDFFF)) return -1;
        *p = s + 3;
    } else if ((s[0] & 0xF8) == 0xF0) {
        if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80) return -1;
        c = (u32)(s[0] & 0x07) << 18 | (u32)(s[1] & 0x3F) << 12 |
            (u32)(s[2] & 0x3F) << 6 | (s[3] & 0x3F);
        if (c < 0x10000 || c > 0x10FFFF) return -1;
        *p = s + 4;
    } else return -1;
    *out = c;
    return 0;
}

/* UTF-16 code units, which is what APFS counts. */
static int utf16_units(const char *name, unsigned *units) {
    const u8 *p = (const u8 *)name;
    unsigned n = 0;
    u32 c;
    while (*p) {
        if (decode(&p, &c)) return -1;
        n += c >= 0x10000 ? 2 : 1;
    }
    *units = n;
    return 0;
}

/* What APFS refuses to create. `/` and NUL cannot appear in a component by
 * construction; the rest is policy. */
int fs_name_check(const char *name) {
    if (!name || !*name) return FS_NAME_INVALID;
    if (kstr_eq(name, ".") || kstr_eq(name, "..")) return FS_NAME_INVALID;
    unsigned units;
    if (utf16_units(name, &units)) return FS_NAME_INVALID;      /* bad UTF-8 */
    if (units > FS_NAME_MAX_UNITS) return FS_NAME_TOO_LONG;
    /* apple_name_hash22 validates the code points against the pinned
     * normalization tables and returns <0 for input APFS will not store. */
    u32 h;
    if (apple_name_hash22(&un_io, name, APPLE_NAME_APFS_NORMAL, &h) < 0)
        return FS_NAME_INVALID;
    return FS_NAME_OK;
}

int fs_name_equal(const char *a, const char *b, int case_insensitive) {
    if (!a || !b) return 0;
    if (!case_insensitive && kstr_eq(a, b)) return 1; /* exact fast path */
    int r = apple_name_equal(&un_io, a, b,
                             case_insensitive ? APPLE_NAME_APFS_FOLD
                                              : APPLE_NAME_APFS_NORMAL);
    return r;                                          /* 1, 0 or -1 invalid */
}

int fs_name_hash(const char *name, int case_insensitive, u32 *out) {
    if (!name || !out) return -1;
    return apple_name_hash22(&un_io, name,
                             case_insensitive ? APPLE_NAME_APFS_FOLD
                                              : APPLE_NAME_APFS_NORMAL, out);
}

/* TMCBFS2's on-disk name field is 48 bytes; APFS allows names that do not fit.
 * The caller must refuse rather than truncate: truncation silently aliases two
 * distinct APFS names onto one stored name. */
int fs_name_fits_stored(const char *name, unsigned capacity) {
    if (!name || !capacity) return 0;
    unsigned n = 0;
    while (name[n]) n++;
    return n < capacity;
}
