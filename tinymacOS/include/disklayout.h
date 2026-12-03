#pragma once
#include "sha256.h"
#include "partition.h"
#define LESP 2048u
#define NESP 49152u /* 24 MiB: Install.esp payload (System-disk.vol + anchors) */
#define LDATA (LESP+NESP)
#define NDATA 6288u  /* bounded TMCSEED2 installer transport capacity, sectors */
#define NPART 57344u /* historical minimum layout/discovery span, not an FS2 capacity limit */
#define NREC 20480u /* 10 MiB Recovery HD: RECOVERY.EFI image + BaseSystem.dmg */
#define INSTALL_DATA_MIN 63632u /* compatible minimum installation data extent, sectors */
#define MINSECT 131072u /* scan eligible from 64 MiB; install refuses post-scan if layout cannot fit */
#define CHUNK 256u
#define RESTORE_AT(z) ((z)-33u-NESP-1u)
#define REC_AT(z) (RESTORE_AT(z)-NREC)
static const u8 esp_type[] = {0x28, 0x73, 0x2a, 0xc1, 0x1f, 0xf8, 0xd2, 0x11, 0xba, 0x4b, 0, 0xa0, 0xc9, 0x3e, 0xc9, 0x3b};
/* The GPT type stamped on the data partition of a native install. Which GUID
 * that is belongs to the backend, so it is not duplicated here: callers use
 * fsctl_partition_type(). Kept as a macro so existing call sites that took the
 * type by address keep working, but it now resolves at run time. */
#define dat_type (fsctl_partition_type())
/* Declared, not included: disklayout.h is pulled in by host tools that must not
 * depend on kernel/k.h types. See partition.h for the same reasoning. */
const u8 *fsctl_partition_type(void);
static const u8 src_type[] = {0x74, 0x4d, 0x43, 0x32, 0x50, 0x61, 0x4d, 0x41, 0xb9, 0x67, 0x38, 0xda, 0xd2, 0xd7, 0xe0, 0x7d};
typedef struct PACK {
    u8 type[16], id[16];
    u64 start, end, attrs;
    u16 name[36];
} Part;
typedef struct PACK {
    u8 sig[8];
    u32 rev, size, crc, res;
    u64 at, other, first, last;
    u8 guid[16];
    u64 entries;
    u32 num, entrysize, ecrc;
    u8 pad[420];
} Gpt;
typedef struct PACK {
    u8 magic[8], disk[16];
    u32 sectors, ver;
    u8 digest[32], pad[448];
} Seal;
_Static_assert(sizeof(Seal) == 512 && sizeof(Gpt) == 512 && sizeof(Part) == 128, "media ABI");
typedef struct {
    int(*io)(int, u64, u32, void *, int);
    int(*flush)(int);
    int d;
    u64 z;
    int(*raw)(int,u64,u32,void*,int); /* optional metadata-only raw path */
    u32 logical_bytes; /* 0 defaults to 512; IO coordinates stay 512-byte units */
} Medium;
static inline u32 medium_scale(const Medium*m){return m->logical_bytes==4096?8u:m->logical_bytes==0||m->logical_bytes==512?1u:0u;}
static inline u64 medium_source(const Medium*m){return medium_scale(m)==8?m->z-40u-NESP-8u:RESTORE_AT(m->z);}
static inline u64 medium_rec(const Medium*m){return medium_source(m)-NREC;}
static inline u64 medium_last(const Medium*m){return medium_scale(m)==8?m->z-41u:m->z-34u;}
u32 sata_logical_bytes(int);
typedef struct {
    int pv, bv, type, container;
    u64 esp,data,rec,source;
    Gpt g;
    Part parts[128];
} Layout;
u32 crc32(const void *, size_t);
int layout_read(Medium *, Layout *);
int verify_system_volume(Medium*);
int restore_os(Medium *);

int partition_scan(Medium *, DiskMap *);
int partition_scan_image(Medium*,DiskMap*);
int filesystem_probe(Medium *,u64,u64);

#include "diskedit.h"
int partition_edit(Medium *,DiskEdit *,int);
