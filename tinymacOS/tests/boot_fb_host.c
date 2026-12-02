/* Host contract test for packed GOP scanout writes. */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../include/handoff.h"
int main(void)
{
    unsigned char pixels[32];
    struct Boot b={.fb=(uintptr_t)pixels,.w=2,.h=2,.stride=3,.bpp=3,.rgb=0};
    memset(pixels,0xaa,sizeof pixels);
    boot_fb_store(&b,1,0,0x00112233);
    assert(pixels[3]==0x33&&pixels[4]==0x22&&pixels[5]==0x11);
    assert(pixels[6]==0xaa);
    b.rgb=1;boot_fb_store(&b,0,1,0x00112233);
    assert(pixels[9]==0x11&&pixels[10]==0x22&&pixels[11]==0x33);
    b.bpp=4;b.rgb=0;boot_fb_store(&b,1,1,0x00112233);
    assert(pixels[16]==0x33&&pixels[17]==0x22&&pixels[18]==0x11&&pixels[19]==0);
    b.rgb=1;boot_fb_store(&b,0,0,0x00112233);
    assert(pixels[0]==0x11&&pixels[1]==0x22&&pixels[2]==0x33&&pixels[3]==0);
    boot_fb_store(&b,2,0,0xffffffff);assert(pixels[0]==0x11);
    return 0;
}
