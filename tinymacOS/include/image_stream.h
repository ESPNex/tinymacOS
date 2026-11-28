/* SPDX-License-Identifier: MIT */
#pragma once
#include "image8.h"
typedef struct Image8Stream Image8Stream;
/* Positional cursor ONLY for retained immutable/pinned image backing. Source,
 * Image8 and run metadata must outlive the cursor and never change. Caller
 * serializes use. open() validates the COMPLETE encoded run with the strict
 * decoder before any window can be returned. RAM is bounded by codec state,
 * not decoded run length. Forward reads retain decoder progress; backward
 * reads outside the retained output window restart, not revalidate, the run.
 * This does not make fs_gate/IRQ-off sections preemptible. */
int image8_stream_supported(u32);
Image8Stream*image8_stream_open(Image8*,const Image8Run*);
int image8_stream_read(Image8Stream*,u64,void*,size_t);
void image8_stream_close(Image8Stream*);
