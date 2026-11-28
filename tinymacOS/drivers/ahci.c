#include "../kernel/k.h"
// Register FIS, one command slot + one physical region per request, 512-byte SATA drives.
#define ND 8
#define MAXS 256
struct PACK Cmd {
    u16 flags, n;
    u32 count;
    u64 table;
    u32 reserved[4];
};
struct PACK Table {
    u8 fis[64], acmd[16], r[48];
    u64 buf;
    u32 res, size;
    u8 pad[112];
};
static struct Cmd list[ND][32] ALIGNED(1024);
static u8 rx[ND][256] ALIGNED(256);
static struct Table table[ND] ALIGNED(128);
/* A timed-out port can still own DMA. Never lend its buffer/tables to a
 * different disk, including ports that failed IDENTIFY during discovery. */
static u8 dma_buffer[ND][MAXS * 512] ALIGNED(4096);
static unsigned disk_port[ND],ports_used;
extern u64 tmc_lx_os_clock_ms(void);
extern void fs_storage_poll(void);
static struct {
    volatile u32 *p;
    u64 sectors;
    char model[41];
    int dead;
} ds[ND];
static int nd;
static int waitclr(volatile u32 *p, u32 mask,u32 timeout)
{
    u64 start=tmc_lx_os_clock_ms();
    for (;;) {
        if (!(*p & mask))
            return 1;
        if(tmc_lx_os_clock_ms()-start>=timeout)return 0;
        fs_storage_poll();
    }
}
static int issue(int d, int op, u64 lba, u32 n, void *b, int wr)
{
    volatile u32 *p = ds[d].p;
    if(ds[d].dead)return -1;
    if(!waitclr(p+8,0x88,1000)){ds[d].dead=1;return -1;}
    u8*bounce=dma_buffer[d];
    struct Cmd *h = list[d];
    struct Table *t = table + d;
    memset(t, 0, sizeof * t);
    memset(h, 0, sizeof * h);
    h->flags = 5 | (wr ? 64 : 0);
    h->n = n ? 1 : 0;
    h->table = (u64)t;
    u8 *f = t->fis;
    f[0] = 0x27;
    f[1] = 0x80;
    f[2] = op;
    f[4] = lba;
    f[5] = lba >> 8;
    f[6] = lba >> 16;
    f[7] = 0x40;
    f[8] = lba >> 24;
    f[9] = lba >> 32;
    f[10] = lba >> 40;
    f[12] = n;
    f[13] = n >> 8;
    if (n) {
        t->buf = (u64)bounce;
        t->size = n * 512 - 1;
        if (wr)
            memcpy(bounce, b, n * 512);
    }
    p[4] = ~0u;
    p[12] = ~0u;
    asm volatile("mfence":::"memory");
    p[14]=1;
    if (!waitclr(p + 14, 1,30000)) {
        ds[d].dead = 1;
        return -1;
    }
    asm volatile("lfence":::"memory");
    if ((p[4]&(1u<<30))||(p[8]&1))
        return -1;
    if (n&&!wr)
        memcpy(b, bounce, n*512);
    return 0;
}
void ahci_init(void)
{
    u32 dev = pci_find(0x010601);
    volatile u32 *h = dev ? pci_mmio(dev, 5) : 0;
    if (!h) {
        logstr("[ahci] absent\n");
        return;
    }
    if (h[9] & 1) {
        h[10] |= 2;
        if (!waitclr(h + 10, 17,1000))
            return;
    }
    h[1] = (h[1] | 0x80000000u) & ~2u;
    u32 pi = h[3];
    device_add("SATA / AHCI", "storage", 0);
    for (int i = 0; i < 32 && ports_used < ND; i++)
        if (pi & (1u << i)) {
            volatile u32 *p = h + 64 + 32 * i;
            if ((p[10] & 15) != 3 || p[9] != 0x101)
                continue;
            p[6] &= ~1u;
            if (!waitclr(p + 6, 1 << 15,1000))
                continue;
            p[6] &= ~16u;
            if (!waitclr(p + 6, 1 << 14,1000))
                continue;
            unsigned d=ports_used++;
            ds[d].p = p;
            p[0] = (u64)list[d];
            p[1] = 0;
            p[2] = (u64)rx[d];
            p[3] = 0;
            p[5] = 0;
            p[4] = ~0u;
            p[12] = ~0u;
            p[6] |= 16;
            p[6] |= 1;
            u16 id[256];
            if (issue(d, 0xec, 0, 1, id, 0))
                continue;
            if ((id[106] & 0xd000) == 0x5000 && (id[117] != 256 || id[118]))
                continue;
            u64 z = 0;
            memcpy(&z, id + 100, 8);
            if (!z)
                z = (u32)id[60] | (u32)id[61] << 16;
            if (!z || z > TMC_DISK_MAX_SECTORS)
                continue;
            ds[d].sectors = z;
            for (int j = 0; j < 20; j++) {
                ds[d].model[j * 2] = id[27 + j] >> 8;
                ds[d].model[j * 2 + 1] = id[27 + j];
            }
            for (int j = 39; j >= 0 && ds[d].model[j] == ' '; j--)
                ds[d].model[j] = 0;
            logstr("[ahci] SATA ");
            lognum(d);
            logstr(" sectors=");
            lognum(z);
            logstr(" ");
            logstr(ds[d].model);
            logstr("\n");
            disk_port[nd++]=d;
        }
}
int ahci_count(void)
{
    return nd;
}
u64 ahci_size(int d)
{
    return d >= 0 && d < nd ? ds[disk_port[d]].sectors : 0;
}
const char *ahci_model(int d)
{
    return d >= 0 && d < nd ? ds[disk_port[d]].model : "";
}
int ahci_io(int d, u64 l, u32 n, void *b, int wr)
{
    if(d<0||d>=nd||!b||!n||n>MAXS||(wr!=0&&wr!=1))return -1;
    unsigned port=disk_port[d];if(l>ds[port].sectors||n>ds[port].sectors-l)return -1;
    u32 flags;rec_lock(&fs_gate,&flags);int r=issue(port,wr?0x35:0x25,l,n,b,wr);rec_unlock(&fs_gate,flags);return r;
}
int ahci_flush(int d)
{
    if(d<0||d>=nd)return -1;u32 flags;rec_lock(&fs_gate,&flags);int r=issue(disk_port[d],0xea,0,0,0,0);rec_unlock(&fs_gate,flags);return r;
}
