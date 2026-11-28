/* SPDX-License-Identifier: MIT
 * Native chunk adapter over the unchanged pinned MIT decoder. Only this
 * symbol and its reachable decoder functions survive the codec ld -r GC.
 * The caller retains at most 65536 bytes immediately preceding destination;
 * this covers every 16-bit LZBITMAP repetition period across chunk boundaries.
 */
#include "../vendor/libzbitmap/libzbitmap.c"
int tmc_zbm_chunk(void*dest,size_t capacity,const void*src,size_t bytes,size_t history,size_t*out){
 if(!dest||!src||!out||history>65536)return ZBM_INVAL;
 struct zbm_state state={0};state.src=src;state.src_left=bytes;
 state.dest=dest;state.dest_left=capacity;state.prewritten=history;
 int r=zbm_handle_chunk(&state);if(r)return r;
 if(state.len!=bytes||state.written!=state.decmp_len)return ZBM_INVAL;
 *out=state.written;return 0;
}
