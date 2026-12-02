#pragma once
#include <stdint.h>
struct Boot {
    uint64_t fb, map, bytes, step, rsdp;
    uint32_t w, h, stride, rgb;
    uint64_t image, image_len, efi, efi_len, install_esp, install_len, recovery_img, recovery_len, volume, volume_len;
    unsigned char entropy[16], esp_id[16];
    uint32_t rng_ok;
    uint32_t nmodes;              /* runtime-switchable GOP modes (w<<16|h) */
    uint32_t modes[24];
    uint32_t boot_flags;        /* TMC_BOOT_VERBOSE etc. */
    uint32_t recovery;            /* set by the dedicated Recovery kernel */
    uint64_t install_4k, recovery_4k; /* verified 4096-byte FAT media, live only */
    uint32_t csr;                 /* SIP config from NVRAM: bit0 = enabled */
    /* Append-only: keep all old handoff offsets, including SIP, unchanged. */
    uint64_t firmware_magic,firmware_cr3,firmware_default,firmware_stack;
    uint32_t bpp;                 /* physical scanout bytes/pixel: 3 (packed) or 4 */
};
static inline uint32_t boot_fb_bpp(const struct Boot *b){return b&&b->bpp==3?3:4;}
static inline uint32_t boot_fb_native_pixel(const struct Boot *b,uint32_t v)
{
    return b&&b->rgb?((v&255u)<<16)|(v&0x0000ff00u)|((v>>16)&255u):v;
}
static inline void boot_fb_store(const struct Boot *b,uint32_t x,uint32_t y,uint32_t v)
{
    if(!b||!b->fb||x>=b->w||y>=b->h)return;
    uint32_t n=boot_fb_bpp(b),v2=boot_fb_native_pixel(b,v);
    volatile uint8_t*p=(volatile uint8_t*)b->fb+((uint64_t)y*b->stride+x)*n;
    p[0]=(uint8_t)v2;p[1]=(uint8_t)(v2>>8);p[2]=(uint8_t)(v2>>16);if(n==4)p[3]=(uint8_t)(v2>>24);
}
struct Elf {
    unsigned char id[16];
    uint16_t type, machine;
    uint32_t version;
    uint64_t entry, phoff, shoff;
    uint32_t flags;
    uint16_t ehsize, phentsize, phnum, shentsize, shnum, shstr;
};
struct Ph {
    uint32_t type, flags;
    uint64_t off, va, pa, filesz, memsz, align;
};
