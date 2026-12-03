/* SPDX-License-Identifier: MIT
 * Neutral native-filesystem contract.
 *
 * This is phase 1 of the TMCBFS2 -> APFS replacement: it names the operations
 * the kernel needs from a native filesystem and states, for each one, what the
 * semantics must be, independently of which backend implements it.
 *
 * Two rules make the migration safe:
 *
 *   1. A backend that does not implement an operation returns FS_CTL_NOENT and
 *      nothing else. FS_CTL_NOENT means "this filesystem cannot serve this
 *      call", never "the file does not exist". The dispatcher may then try the
 *      next backend. Any other value is an answer and must not be retried:
 *      falling through on an error is how you write to the wrong filesystem.
 *
 *   2. Every operation declares whether it changes on-disk state. A backend
 *      that reports FS_CAP_WRITE but is asked to perform a mutating operation
 *      it has not implemented returns FS_CTL_UNSUPPORTED, which the dispatcher
 *      reports to the caller verbatim. It never silently succeeds.
 *
 * Capabilities are declarative and are the only thing the installer, Disk
 * Utility and Terminal may branch on. A capability is set only when the
 * operation exists AND has been verified against an independent checker; see
 * docs/APFS-FSCK-CERTIFICATION.md for the evidence each one requires.
 */
#pragma once
#include "base.h"
#include "abi.h"

/* The kernel defines `typedef struct {...} Process;` — an anonymous struct, so
 * it cannot be forward-declared. The contract instead names the tag, and
 * kernel/k.h is changed to `typedef struct Process {...} Process;` so the two
 * agree. Nothing here dereferences a process. */
struct Process;


/* Return codes. These are deliberately few: a backend must be able to answer
 * without inventing errno-style distinctions the callers do not use. */
enum {
    FS_CTL_OK = 0,
    FS_CTL_NOENT = -2,        /* not implemented here: try another backend */
    FS_CTL_UNSUPPORTED = -3,  /* recognised but refused: do NOT retry */
    FS_CTL_INVALID = -4,      /* bad argument, or path outside this volume */
    FS_CTL_IO = -5,           /* medium failed; caller must assume uncertainty */
    FS_CTL_READ_ONLY = -6,    /* volume is mounted or configured read-only */
    FS_CTL_EXISTS = -7,
    FS_CTL_NOT_EMPTY = -8,
    FS_CTL_FULL = -9,
    FS_CTL_NAMETOOLONG = -10,
};

/* Capability bits. Report what is true, not what is planned. */
enum {
    FS_CAP_READ = 1u << 0,        /* stat, list, open-read, read, seek */
    FS_CAP_WRITE = 1u << 1,       /* create, write, truncate, remove, move, touch */
    FS_CAP_DIRS = 1u << 2,        /* directory create/remove */
    FS_CAP_SNAPSHOT = 1u << 3,    /* create, list, restore, delete, verify */
    FS_CAP_ACCOUNTS = 1u << 4,    /* private, non-namespace account slots */
    FS_CAP_ENCRYPTION = 1u << 5,  /* encrypted volumes, lock state */
    FS_CAP_INSTALL = 1u << 6,     /* seed a bootable system tree */
    FS_CAP_FOREIGN = 1u << 7,     /* sane behaviour on foreign volumes */
    FS_CAP_CRASH_SAFE = 1u << 8,  /* old-or-new after power loss, verified */
};

/* What a medium says it is, before any mount. A probe runs against a disk that
 * may be anything, so it must only read and must never write. */
enum { FS_PROBE_NO = 0, FS_PROBE_YES, FS_PROBE_READ_ERROR };

typedef struct FsBackend FsBackend;

/* Per-volume identity. A backend owns one of these per mounted filesystem. */
typedef struct {
    const FsBackend *ops;
    void *state;          /* backend-private; never interpreted by callers */
    u32 capabilities;
    u32 backend_id;       /* FS_BACKEND_* in volumes.h */
    int read_only;
    const char *format_name; /* what a user is shown; NULL = backend name */
} FsMount;

/* Operation groups. Each function takes the mount, so the dispatcher never
 * carries implicit global state and a test can mount both backends at once. */
struct FsBackend {
    const char *name;

    /* Identity on disk. This is how a backend is recognised before it is
     * mounted, and it belongs to the backend for the same reason its name
     * does: when APFS takes over as the native filesystem, the bytes that say
     * "this volume is mine" change with it, and nothing outside the backend
     * should have to learn the new ones. `probe` reads the first block of the
     * medium (512 bytes at `base`) and answers FS_PROBE_*; it must not write.
     * `partition_type` is the GPT type GUID written when this backend formats
     * a partition, NULL if its partitions carry no signature type. */
    int (*probe)(const void *block512, u64 base);
    const u8 *partition_type;
    int partition_fs;   /* the FS_* value a disk this backend claims reports as */

    /* Identity and lifecycle. mount prepares state and validates the medium;
     * it must not write. */
    int (*mount)(FsMount *m, int disk, u64 base, u64 sectors);
    void (*umount)(FsMount *m);
    u32 (*capabilities)(FsMount *m);

    /* Namespace, path-based. Paths are absolute UTF-8 from the volume root. */
    int (*stat)(FsMount *m, const char *path, Dirent *out);
    int (*list)(FsMount *m, const char *path, Dirent *out, int cap, int skip);
    int (*create)(FsMount *m, const char *path, int dir);
    int (*remove)(FsMount *m, const char *path, unsigned flags);
    int (*move)(FsMount *m, const char *from, const char *to);
    int (*touch)(FsMount *m, const char *path);

    /* Open files. Handles are the kernel's FD indices; the backend stores its
     * own per-handle state in fd->inode / fd->snapshot and must clear it in
     * close. */
    int (*open)(FsMount *m, struct Process *p, const char *path, int write);
    int (*close)(FsMount *m, struct Process *p, int fd);
    int (*read)(FsMount *m, struct Process *p, int fd, void *buf, int count);
    int (*write)(FsMount *m, struct Process *p, int fd, const void *buf, int count);
    int (*seek)(FsMount *m, struct Process *p, int fd, u64 offset);
    i64 (*write_at)(FsMount *m, struct Process *p, int fd, u64 off, const void *buf, size_t n);

    /* Private account slots: reachable only through this call, never through
     * the file namespace. */
    int (*account)(FsMount *m, int slot, void *buf, int write);

    /* Preferences live in the volume, not in the kernel. */
    int (*prefs)(FsMount *m);

    /* Bind the user's home name. TMCBFS2 keeps it as backend state; APFS has
     * no such concept (a home is a path), so an APFS backend simply does not
     * implement this and the call returns FS_CTL_UNSUPPORTED. */
    int (*home_bind)(FsMount *m, const char *name);

    /* Snapshots. Names are backend-bounded; callers must not assume a length. */
    int (*snap_create)(FsMount *m, const char *name);
    int (*snap_list)(FsMount *m, void *out, int cap);
    int (*snap_page)(FsMount *m, void *out, int cap, int skip);
    int (*snap_restore)(FsMount *m, const char *name);
    int (*snap_delete)(FsMount *m, const char *name);
    int (*snap_verify)(FsMount *m, const char *name);

    /* Volume statistics and encryption state. */
    int (*info)(FsMount *m, FsInfo *out);
    int (*enc)(FsMount *m, int op, const char *password, EncInfo *out);
};

/* Dispatch. Each helper returns the first non-FS_CTL_NOENT answer from the
 * registered backends, in registration order, or FS_CTL_NOENT if none can
 * serve the call. `active` is the volume that owns `/` and the user tree. */
void fsctl_reset(void);
int  fsctl_register(FsMount *m);
FsMount *fsctl_root(void);

int fsctl_stat(const char *path, Dirent *out);
int fsctl_list(const char *path, Dirent *out, int cap, int skip);
int fsctl_create(const char *path, int dir);
int fsctl_remove(const char *path, unsigned flags);
int fsctl_move(const char *from, const char *to);
int fsctl_touch(const char *path);
int fsctl_open(struct Process *p, const char *path, int write);
int fsctl_close(struct Process *p, int fd);
i64 fsctl_read(struct Process *p, int fd, void *buf, int count);
i64 fsctl_write(struct Process *p, int fd, const void *buf, int count);
int fsctl_seek(struct Process *p, int fd, u64 offset);
i64 fsctl_write_at(struct Process *p, int fd, u64 off, const void *buf, size_t n);
int fsctl_account(int slot, void *buf, int write);
int fsctl_prefs(void);
int fsctl_home_bind(const char *name);
int fsctl_snap_create(const char *name);
int fsctl_snap_list(void *out, int cap);
int fsctl_snap_page(void *out, int cap, int skip);
int fsctl_snap_restore(const char *name);
int fsctl_snap_delete(const char *name);
int fsctl_snap_verify(const char *name);
int fsctl_info(FsInfo *out);

/* Recognition. fsctl_probe asks every registered backend in turn what a disk
 * says it is: the first FS_PROBE_YES wins, and `fs` receives the value the
 * partition scanner should report. A read error is an answer (the disk could
 * not be classified), not a fallthrough. When no backend claims the first
 * block, the caller keeps its own signature table for foreign filesystems. */
int fsctl_probe(const void *block512, u64 base, int *fs);
/* The GPT type GUID the native backend stamps on its partitions, or NULL. */
const u8 *fsctl_partition_type(void);
int fsctl_enc(int op, const char *password, EncInfo *out);
u32 fsctl_capabilities(void);
/* Name of the backend that owns the root volume, or "none". This is what the
 * installer and Disk Utility must display instead of hard-coding a format
 * name: relabelling the filesystem before it really is APFS is exactly the
 * false claim this work removed elsewhere. */
const char *fsctl_backend_name(void);
/* The name to show a user for the native filesystem of a mounted volume.
 *
 * This is NOT fsctl_backend_name(): the backend is the code that implements the
 * contract ("tmcbfs2"), while this is the format a person sees ("TMCBFS2"). They
 * are separate on purpose — an APFS backend will implement the same contract and
 * must not inherit TMCBFS2's label, and vice versa. Installer and Disk Utility
 * must call this instead of hard-coding a format name, so that relabelling is a
 * consequence of the backend changing rather than a separate edit that can be
 * forgotten (or made prematurely, which is how a system ends up claiming APFS
 * while formatting TMCBFS2). */
const char *fsctl_format_name(void);

/* The same rule applied to on-disk identity, and the end of the three
 * exceptions an earlier revision of this work left behind:
 *
 *   - the volume signature (fsctl_probe),
 *   - the GPT type of a native partition (fsctl_partition_type),
 *   - the name a partition scanner reports (FS_NATIVE, resolved through
 *     filesystem_name()).
 *
 * All three used to be literals in shared code, on the argument that they
 * described "the format on disk" rather than a mount. That argument does not
 * survive a change of architecture: when APFS becomes the native filesystem
 * the bytes it recognises, the GUID it stamps and the name it reports all
 * change, and anything that learned them separately would keep answering
 * TMCBFS2. So a backend now declares them beside its own name, and code that
 * is not the backend asks the contract.
 *
 * Spine, clarified because it is easy to confuse: fs_init() registers the
 * backend, which is what sets rootfs; discovery, mounting and formatting all
 * happen after that. Every call below is therefore answerable from the moment
 * any caller of the storage layer can run. The backend itself does not use
 * these to recognise its own media -- it reads its own header -- because a
 * dispatcher cannot be what tells a filesystem who it is, and in host tools
 * there is no dispatcher at all. */
