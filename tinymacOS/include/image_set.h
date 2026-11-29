/* SPDX-License-Identifier: MIT */
#pragma once
#include "image8.h"
#define IMAGE8_FUSION_MARKER 0x4000000000000000ull
#define IMAGE8_FUSION_TIER2 0xfffffffeu
typedef struct Image8Part {struct Image8Part*next;void*handle;u64 file_bytes,first,offset,length;} Image8Part;
typedef struct {
 void*context;Image8Part first,*tail,*metadata;u64 bytes,data_bytes,metadata_offset,metadata_bytes;unsigned count;int segmented;
 u8 footer[512];
 int(*open)(void*,u32,void**,u64*);int(*read)(void*,void*,u64,void*,size_t);void(*close)(void*,void*);
 void*(*alloc)(void*,size_t);void(*free)(void*,void*);
} Image8Set;
/* Takes ownership of first_handle even on failure; release on either result.
 * Each additional handle must pin/freeze its complete backing lifetime.
 * Index 0 requests the data companion of an explicitly selected AppleDouble
 * ._ sidecar; normal UDIF segments start at index 2. Reserved index
 * IMAGE8_FUSION_TIER2 requests the raw Fusion companion. Both handles must
 * remain independently frozen/pinned. No implicit host xattrs.
 * The virtual source concatenates data forks (not the container files) and
 * exposes a normalized UDIF descriptor without copying any encoded payload. */
int image8_set_open(Image8Set*,void*,void*,u64,int(*)(void*,u32,void**,u64*),int(*)(void*,void*,u64,void*,size_t),void(*)(void*,void*),void*(*)(void*,size_t),void(*)(void*,void*));
int image8_set_read(Image8Set*,u64,void*,size_t);
void image8_set_release(Image8Set*);
