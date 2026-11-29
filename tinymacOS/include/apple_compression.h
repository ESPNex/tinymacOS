/* SPDX-License-Identifier: MIT */
#pragma once
#include "base.h"
/* Same decmpfs carrier interface for HFS+ and APFS. Reads are positional;
 * NULL output queries size. Resource data is optional for inline types. */
typedef i64(*AppleAttributeRead)(void*,u64,void*,size_t,u64*);
typedef struct {void*context;AppleAttributeRead attribute,resource;} AppleCompressed;
int apple_compressed_info(const AppleCompressed*,u32*,u64*);
i64 apple_compressed_read(const AppleCompressed*,u64,void*,size_t);
#define IMAGE8_DATA_LZVN 0x100u
#define IMAGE8_DATA_LZBITMAP 0x101u
/* decmpfs resource slot: explicit ZBM terminator bounds logical data. */
#define IMAGE8_DATA_LZBITMAP_RESOURCE 0x102u
int image8_data_decode(u32,void*,int(*)(void*,u64,void*,size_t),u64,u64,u64,u64,void*,size_t);
