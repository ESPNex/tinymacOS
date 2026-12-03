/* SPDX-License-Identifier: MIT
 * APFS filename rules for the native namespace.
 */
#pragma once
#include "base.h"

/* APFS bounds a name by UTF-16 code units, not bytes. Apple's FAQ states 255. */
#define FS_NAME_MAX_UNITS 255u

enum { FS_NAME_OK = 0, FS_NAME_INVALID = -1, FS_NAME_TOO_LONG = -2 };

/* Returns FS_NAME_OK, FS_NAME_INVALID or FS_NAME_TOO_LONG. */
int fs_name_check(const char *name);
/* 1 equal, 0 different, -1 invalid input. Normalization-insensitive always,
 * case-insensitive when asked (the macOS default). */
int fs_name_equal(const char *a, const char *b, int case_insensitive);
/* APFS hash22 of the normalized name; the key an APFS directory is ordered by. */
int fs_name_hash(const char *name, int case_insensitive, u32 *out);
/* Would this name fit a fixed on-disk field of `capacity` bytes, terminator
 * included? Truncating instead would alias distinct names. */
int fs_name_fits_stored(const char *name, unsigned capacity);
