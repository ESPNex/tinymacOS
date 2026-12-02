/* SPDX-License-Identifier: MIT */
#pragma once
#include "foreign_volume.h"
enum {APPLE_NAME_EXACT,APPLE_NAME_HFS_NORMAL,APPLE_NAME_HFS_FOLD,APPLE_NAME_APFS_NORMAL,APPLE_NAME_APFS_FOLD};
/* 1 equal, 0 different, -1 invalid UTF8/resources. Pinned Unicode versions,
 * independent of runtime locale and host compiler's Unicode database. */
int apple_name_equal(ForeignIo*,const char*,const char*,int);
/* APFS hashed directory key: CRC-32C of pinned-normalized UTF-32LE, low 22 bits. */
int apple_name_hash22(ForeignIo*,const char*,int,u32*);
