#!/usr/bin/env python3
"""Emit a minimal, structurally valid APFS container for writer-preflight tests.

The layout mirrors what linux-apfs `mkapfs` produces for an 8 MiB container: a
real checkpoint descriptor/data area with ordered ephemeral mappings, a space
manager with an internal-pool bitmap, a main-device chunk-info block plus its
allocation bitmap, container and volume object maps, and a catalog holding only
the two special directories (`root`, `private-dir`).

Independently checked by `apfsck -cuw` and `fsapfsinfo` (see
`tests/test-apfs-write-preflight.sh`). It is NOT a macOS `newfs_apfs` image:
Apple `fsck_apfs` has never seen it.
"""
import struct
import sys
from pathlib import Path

BLOCK = 4096
BLOCK_COUNT = 2048                      # 8 MiB, minimum practical container
XID = 1
INVALID = 0xFFFFFFFF
ROOT_INO, PRIV_INO = 2, 3
ROOT_PARENT = 1

NX_OID = 1
SPACEMAN_OID, REAPER_OID = 0x400, 0x401
VOL_OID, CAT_ROOT_OID = 0x402, 0x403
IP_FQ_OID, MAIN_FQ_OID = 0x404, 0x405

# Object types (Apple File System Reference).
T_NXSB, T_BTREE, T_SPACEMAN, T_CIB, T_CAB = 0x1, 0x2, 0x5, 0x7, 0x6
T_FREE_QUEUE, T_OMAP, T_CKPT_MAP, T_FS = 0x9, 0xB, 0xC, 0xD
T_FSTREE, T_BLOCKREF, T_SNAPMETA, T_REAPER = 0xE, 0xF, 0x10, 0x11
PHYSICAL, EPHEMERAL = 0x40000000, 0x80000000


def fletcher64(buf):
    b = bytearray(buf)
    b[0:8] = b"\0" * 8
    w = struct.unpack("<" + "I" * (len(b) // 4), b)
    m = (1 << 32) - 1
    s1 = sum(w) % m
    s2 = sum((len(w) - i) * x for i, x in enumerate(w)) % m
    c1 = (m - (s1 + s2)) % m
    c2 = (m - (s1 + c1)) % m
    return (c2 << 32) | c1


class Image:
    def __init__(self):
        self.blocks = [bytearray(BLOCK) for _ in range(BLOCK_COUNT)]

    def obj(self, bno, oid, otype, subtype=0):
        b = self.blocks[bno]
        struct.pack_into("<QQII", b, 8, oid, XID, otype, subtype)
        return b

    def seal(self, bno):
        struct.pack_into("<Q", self.blocks[bno], 0, fletcher64(self.blocks[bno]))

    def render(self):
        return b"".join(bytes(b) for b in self.blocks)


def btree_node(img, bno, oid, otype, subtype, records, info_flags,
               key_sz=0, val_sz=0, fixed=False):
    """Write one root+leaf b-tree node holding `records` as (key, value) pairs.

    Offset semantics (verified against apfsck's node_locate_data):
        toc    = 0x38 + btn_table_space.off
        key    = toc + btn_table_space.len
        free   = key + btn_free_space.off
        data   = free + btn_free_space.len
    Keys grow upward from `key`, values grow downward from the end of the value
    area, which stops 40 bytes short of the block end for the info footer.
    """
    b = img.obj(bno, oid, otype, subtype)
    flags = 0x1 | 0x2 | (0x4 if fixed else 0)        # ROOT | LEAF | FIXED_KV_SIZE
    n = len(records)
    stride = 4 if fixed else 8
    # Fixed-size trees preallocate the whole table, as mkapfs' min_table_size does.
    if fixed:
        toc_len = ((BLOCK - 0x38) // (key_sz + val_sz + 4)) * 4
    else:
        # Variable trees reserve room for a few records, as mkapfs does.
        toc_len = max(n, 16) * stride
    toc_off = 0
    key_base = 0x38 + toc_off + toc_len
    info_at = BLOCK - 40
    total_vals = sum(len(v) for _, v in records)
    total_keys = sum(len(k) for k, _ in records)
    # Space between the last key and the first value is the free gap.
    free_len = (info_at - total_vals) - (key_base + total_keys)
    if free_len < 0:
        raise ValueError("node overflow")
    kp = key_base
    vp = info_at - total_vals
    for i, (k, v) in enumerate(records):
        b[kp:kp + len(k)] = k
        b[vp:vp + len(v)] = v
        if fixed:                                   # apfs_kvoff
            struct.pack_into("<HH", b, 0x38 + toc_off + i * 4,
                             kp - key_base, (info_at - total_vals + total_vals) - vp)
        else:                                       # apfs_kvloc
            struct.pack_into("<HHHH", b, 0x38 + toc_off + i * 8,
                             kp - key_base, len(k), info_at - vp, len(v))
        kp += len(k)
        vp += len(v)
    struct.pack_into("<HH", b, 0x20, flags, 0)          # btn_flags, btn_level
    struct.pack_into("<I", b, 0x24, n)                  # btn_nkeys
    struct.pack_into("<HH", b, 0x28, toc_off, toc_len)  # table space
    struct.pack_into("<HH", b, 0x2C, total_keys, free_len)
    struct.pack_into("<HH", b, 0x30, 0xFFFF, 0)         # key free list: invalid
    struct.pack_into("<HH", b, 0x34, 0xFFFF, 0)         # val free list: invalid
    struct.pack_into("<IIII", b, info_at, info_flags, BLOCK, key_sz, val_sz)
    # An empty fixed-size tree still reports the fixed key/value sizes as the
    # longest ones, which is what mkapfs' empty free-queue nodes carry.
    struct.pack_into("<II", b, info_at + 16,
                     max((len(k) for k, _ in records), default=key_sz),
                     max((len(v) for _, v in records), default=val_sz))
    struct.pack_into("<QQ", b, info_at + 24, n, 1)
    img.seal(bno)


def put_omap(img, bno, tree_oid, flags):
    b = img.obj(bno, bno, PHYSICAL | T_OMAP)
    struct.pack_into("<I", b, 0x20, flags)          # om_flags
    struct.pack_into("<I", b, 0x24, 0)              # om_snap_count
    struct.pack_into("<II", b, 0x28, PHYSICAL | T_BTREE, PHYSICAL | T_BTREE)
    struct.pack_into("<Q", b, 0x30, tree_oid)       # om_tree_oid
    struct.pack_into("<Q", b, 0x38, 0)              # om_snapshot_tree_oid
    struct.pack_into("<Q", b, 0x40, 0)              # om_most_recent_snap
    img.seal(bno)


def cat_key(oid, rtype):
    return struct.pack("<Q", oid | (rtype << 60))


# CRC-32C over the pinned-normalization UTF-32LE code points, low 22 bits.
# Kept in step with storage/apple_unicode.c: apple_name_hash22 is the single
# source of truth, and a mismatched hash makes every dentry key unreadable.
def _crc32c(points):
    crc = 0xFFFFFFFF
    for cp in points:
        for shift in (0, 8, 16, 24):
            crc ^= (cp >> shift) & 0xFF
            for _ in range(8):
                crc = (crc >> 1) ^ (0x82F63B78 & -(crc & 1))
    return crc & 0x3FFFFF


def name_hash22(name):
    """APFS name hash: ASCII names normalize to themselves, which is all this
    fixture stores."""
    assert all(ord(c) < 0x80 for c in name), "fixture only needs ASCII names"
    return _crc32c([ord(c) for c in name])


def dentry_key(parent, name):
    raw = name.encode() + b"\0"
    return cat_key(parent, 9) + struct.pack("<I", (name_hash22(name) << 10) | len(raw)) + raw


def dentry_val(ino, flags=0x4):
    return struct.pack("<QQH", ino, 0, flags)


def file_inode_val(ino, name, size):
    """Regular-file inode: fixed header, NAME (type 4) and DSTREAM (type 8).

    The data stream xfield is the 40-byte apfs_dstream carrying the logical and
    allocated sizes, so a reader can resolve the file without extra records.
    """
    head = bytearray(0x5C)
    struct.pack_into("<Q", head, 0x00, ROOT_INO)      # parent: the real root inode
    struct.pack_into("<Q", head, 0x08, ino)
    struct.pack_into("<Q", head, 0x30, 0x8000)        # internal_flags: NO_RSRC_FORK
    struct.pack_into("<I", head, 0x38, 1)             # nlink (files use this slot)
    struct.pack_into("<H", head, 0x50, 0o100644)      # regular file
    name_bytes = name.encode() + b"\0"
    name_pad = (len(name_bytes) + 7) & ~7
    dstream = struct.pack("<QQQQQ", size, BLOCK, 0, size, size)  # 40-byte apfs_dstream
    body = name_bytes + b"\0" * (name_pad - len(name_bytes)) + dstream
    blob = struct.pack("<HH", 2, len(body))
    blob += struct.pack("<BBH", 4, 0x02, len(name_bytes))
    blob += struct.pack("<BBH", 8, 0x20, len(dstream))
    return bytes(head) + blob + body


def inode_val(ino, mode, name, parent=ROOT_PARENT, nlink=0, nchildren=0):
    """Inode value with the mandatory NAME xfield (type 4, flags 0x02)."""
    head = bytearray(0x5C)
    struct.pack_into("<Q", head, 0x00, parent)
    struct.pack_into("<Q", head, 0x08, ino)
    struct.pack_into("<Q", head, 0x30, 0x8000)      # internal_flags: NO_RSRC_FORK
    # apfs_inode_val unions nchildren (directories) with nlink (files) at 0x38.
    struct.pack_into("<II", head, 0x38, nchildren if mode & 0o40000 else nlink, 0)
    struct.pack_into("<H", head, 0x50, mode)
    nbytes = name.encode() + b"\0"
    padded = (len(nbytes) + 7) & ~7
    return bytes(head) + struct.pack("<HH", 1, padded) + struct.pack("<BBH", 4, 0x02, len(nbytes)) \
        + nbytes + b"\0" * (padded - len(nbytes))


def build(dest, label="TMCFIX"):
    img = Image()

    # Geometry taken from mkapfs' own layout for an 8 MiB container, so that
    # apfsck's independently computed allocation bitmap matches ours exactly.
    DESC_BASE, DESC_BLOCKS = 1, 8
    DATA_BASE, DATA_BLOCKS = 9, 52
    CPOINT_END = DATA_BASE + DATA_BLOCKS               # 61
    (MAIN_OMAP_B, MAIN_OMAP_ROOT_B, VOL_B, VOL_OMAP_B,
     VOL_OMAP_ROOT_B, CAT_ROOT_B, EXTREF_B, SNAPMETA_B) = range(CPOINT_END, CPOINT_END + 8)
    IP_BMAP_B = 71
    IP_BMAP_BLOCKS = 16
    IP_BASE = 87
    IP_BLOCK_COUNT = 6   # (chunks + CIBs + CABs) * 3, as mkapfs lays it out
    CHUNK_BITMAP = IP_BASE                            # IP block 0
    CIB_B = IP_BASE + 1                               # IP block 1
    REAPER_B, SPACEMAN_B = DATA_BASE, DATA_BASE + 1
    IP_FQ_B, MAIN_FQ_B = DATA_BASE + 2, DATA_BASE + 3
    FILE_INO = 16                                    # 4/5 are reserved by APFS
    FIRST_FREE = 93

    def used_block_numbers():
        """Every allocated block, in the order mkapfs allocates them.

        Blocks 69 and 70 stay free: mkapfs starts the internal-pool bitmap ring
        at CPOINT_END + 10, leaving that two-block gap behind the volume's trees.
        """
        nums = list(range(0, CPOINT_END + 8))          # 0..68
        nums += list(range(IP_BMAP_B, IP_BMAP_B + IP_BMAP_BLOCKS))   # 71..86
        nums += list(range(IP_BASE, IP_BASE + IP_BLOCK_COUNT))       # 87..92
        return nums

    # ---- reaper (ephemeral) ----
    rp = img.obj(REAPER_B, REAPER_OID, EPHEMERAL | T_REAPER)
    struct.pack_into("<Q", rp, 0x20, 1)             # next_reap_id
    struct.pack_into("<I", rp, 0x40, 1)             # flags: BHM
    struct.pack_into("<I", rp, 0x6C, BLOCK - 0x70)  # state buffer size
    img.seal(REAPER_B)

    # ---- space manager (ephemeral) ----
    sm = img.obj(SPACEMAN_B, SPACEMAN_OID, EPHEMERAL | T_SPACEMAN)
    struct.pack_into("<IIII", sm, 0x20, BLOCK, 0x8000, 0x7E, 0x1FB)
    # sm_dev[0] (main device). sm_addr_offset points at the CIB address array,
    # which mkapfs places at 0x180 inside the spaceman block.
    struct.pack_into("<QQIIQIIQ", sm, 0x30,
                     BLOCK_COUNT, 1, 1, 0,
                     BLOCK_COUNT - len(used_block_numbers()), 0x180, 0, 0)
    struct.pack_into("<II", sm, 0x90, 0, 16)        # sm_flags, ip_bm_tx_multiplier
    struct.pack_into("<Q", sm, 0x98, IP_BLOCK_COUNT)
    struct.pack_into("<II", sm, 0xA0, 1, IP_BMAP_BLOCKS)
    struct.pack_into("<QQ", sm, 0xA8, IP_BMAP_B, IP_BASE)
    # struct apfs_spaceman_free_queue: count, tree_oid, oldest_xid, node_limit,
    # pad16, pad32, reserved -- 40 bytes each, so the array spans 0xC8..0x13F.
    struct.pack_into("<QQQHH", sm, 0xC8 + 0 * 40, 0, IP_FQ_OID, 0, 1, 0)
    struct.pack_into("<QQQHH", sm, 0xC8 + 1 * 40, 0, MAIN_FQ_OID, 0, 1, 0)
    struct.pack_into("<QQQHH", sm, 0xC8 + 2 * 40, 0, 0, 0, 0, 0)
    # Internal-pool bitmap ring: mkapfs leaves copies 1..15 free and points the
    # list at them, with the tail's next entry marked INVALID.
    struct.pack_into("<HHI", sm, 0x140, 1, 15, 336)
    struct.pack_into("<III", sm, 0x148, 344, 352, 0)
    struct.pack_into("<II", sm, 0x154, 0, 0x520)
    struct.pack_into("<Q", sm, 336, XID)            # ip_bm_xid[0]
    struct.pack_into("<H", sm, 344, 0)              # live bitmap = block 0
    struct.pack_into("<H", sm, 352 + 0 * 2, 0xFFFF)  # free_tail terminator
    for i in range(1, IP_BMAP_BLOCKS):
        struct.pack_into("<H", sm, 352 + i * 2, i + 1 if i + 1 < IP_BMAP_BLOCKS else 0xFFFF)
    # CIB address array, at sm_addr_offset (0x180).
    struct.pack_into("<Q", sm, 0x180, CIB_B)
    img.seal(SPACEMAN_B)

    # ---- free-queue b-trees (empty, fixed, ephemeral) ----
    btree_node(img, IP_FQ_B, IP_FQ_OID, EPHEMERAL | T_BTREE, T_FREE_QUEUE, [],
               0xC, 16, 8, fixed=True)
    btree_node(img, MAIN_FQ_B, MAIN_FQ_OID, EPHEMERAL | T_BTREE, T_FREE_QUEUE, [],
               0xC, 16, 8, fixed=True)

    # ---- chunk-info block + allocation bitmap ----
    cib = img.obj(CIB_B, CIB_B, PHYSICAL | T_CIB)
    struct.pack_into("<II", cib, 0x20, 0, 1)
    struct.pack_into("<QQII", cib, 0x28, XID, 0, BLOCK_COUNT,
                     BLOCK_COUNT - len(used_block_numbers()))
    struct.pack_into("<Q", cib, 0x40, CHUNK_BITMAP)
    img.seal(CIB_B)
    # The chunk allocation bitmap is a raw bitmap with no object header and no
    # checksum, so it must not be sealed.
    bm = img.blocks[CHUNK_BITMAP]
    for bno in used_block_numbers():
        bm[bno // 8] |= 1 << (bno % 8)

    # ---- internal-pool allocation bitmap (a raw bitmap, no checksum) ----
    # Blocks 0 (chunk bitmap) and 1 (chunk-info block) of the internal pool are
    # both live, exactly as mkapfs leaves them.
    img.blocks[IP_BMAP_B][0] = 0x03

    # ---- container object map ----
    put_omap(img, MAIN_OMAP_B, MAIN_OMAP_ROOT_B, 0x1)   # OMAP_MANUALLY_MANAGED
    btree_node(img, MAIN_OMAP_ROOT_B, MAIN_OMAP_ROOT_B, PHYSICAL | T_BTREE,
               T_OMAP,
               [(struct.pack("<QQ", VOL_OID, XID), struct.pack("<IIQ", 0, BLOCK, VOL_B))],
               0x10, 16, 16, fixed=True)

    # ---- volume superblock ----
    vb = img.obj(VOL_B, VOL_OID, T_FS)
    vb[0x20:0x24] = b"APSB"
    struct.pack_into("<Q", vb, 0x28, 0x2)            # features: HARDLINK_MAP_RECORDS
    # apfs_incompatible_features. CASE_INSENSITIVE (1) is what mkapfs writes by
    # default, and it is what makes every directory key carry a name hash. A
    # volume with this bit clear is "normalization sensitive" and stores
    # unhashed dentry keys instead, which is a different on-disk layout.
    struct.pack_into("<Q", vb, 0x38, 0x1)
    vb[0xF0:0x100] = bytes(range(16))   # apfs_vol_uuid
    # Blocks the volume owns: catalog root, volume OMAP, its root node,
    # extent-reference root and snapshot-metadata root.
    struct.pack_into("<Q", vb, 0x58, 5)              # apfs_fs_alloc_count
    struct.pack_into("<I", vb, 0x74, T_BTREE)        # catalog tree: virtual
    struct.pack_into("<II", vb, 0x78, PHYSICAL | T_BTREE, PHYSICAL | T_BTREE)
    struct.pack_into("<QQQQ", vb, 0x80, VOL_OMAP_B, CAT_ROOT_OID, EXTREF_B, SNAPMETA_B)
    struct.pack_into("<Q", vb, 0xB0, FILE_INO + 1)   # next_obj_id
    struct.pack_into("<QQQQQ", vb, 0xB8, 1, 0, 0, 0, 0)  # files, dirs (user dirs only), symlinks, other, snaps
    struct.pack_into("<Q", vb, 0x108, 0x1)           # apfs_fs_flags: UNENCRYPTED
    ident = b"make-apfs-write-fixture.py"
    vb[0x110:0x110 + len(ident)] = ident             # apfs_formatted_by.id
    struct.pack_into("<QQ", vb, 0x130, 0, XID)       # formatted_by timestamp/last_xid
    struct.pack_into("<I", vb, 0x3C0, 3)             # next_doc_id
    vb[0x2C0:0x2C0 + len(label)] = label.encode()
    img.seal(VOL_B)

    # ---- volume object map -> catalog root ----
    put_omap(img, VOL_OMAP_B, VOL_OMAP_ROOT_B, 0x0)
    btree_node(img, VOL_OMAP_ROOT_B, VOL_OMAP_ROOT_B, PHYSICAL | T_BTREE, T_OMAP,
               [(struct.pack("<QQ", CAT_ROOT_OID, XID), struct.pack("<IIQ", 0, BLOCK, CAT_ROOT_B))],
               0x10, 16, 16, fixed=True)

    # ---- catalog: dentry + inode for root and private-dir ----
    recs = []
    # Reproduce mkapfs' catalog exactly: a dentry and an inode for each special
    # directory, all with parent id 1 (APFS_ROOT_DIR_PARENT) and no children.
    for ino, name in ((PRIV_INO, "private-dir"), (ROOT_INO, "root")):
        recs.append((dentry_key(ROOT_PARENT, name), dentry_val(ino)))
    # nchildren must match the number of entries fsck finds under the directory,
    # so the root now reports the one file it holds.
    for ino, name, kids in ((ROOT_INO, "root", 1), (PRIV_INO, "private-dir", 0)):
        recs.append((cat_key(ino, 3),
                     inode_val(ino, 0o40755, name, nlink=0, nchildren=kids)))
    # One regular, empty file. A zero-length inode carries no DSTREAM and needs
    # no extent records, which keeps the profile free of data-fork bookkeeping
    # while still exercising the inode and dentry paths of the preflight.
    recs.append((dentry_key(ROOT_INO, "hello.txt"), dentry_val(FILE_INO, flags=0x8)))
    recs.append((cat_key(FILE_INO, 3), inode_val(FILE_INO, 0o100644, "hello.txt",
                                                parent=ROOT_INO, nlink=1)))

    def cat_order(rec):
        """Order by (object id, record type); dentries tie-break on the hash the
        key itself carries, exactly as apfs's catalog_key_compare_a does."""
        key = rec[0]
        primary = struct.unpack_from("<Q", key)[0]
        oid, rtype = primary & ((1 << 60) - 1), primary >> 60
        if rtype == 9:
            hashed = struct.unpack_from("<I", key, 8)[0]
            return (oid, rtype, hashed >> 10, hashed & 0x3FF, key[12:])
        return (oid, rtype, 0, 0, key[8:])

    recs.sort(key=cat_order)
    btree_node(img, CAT_ROOT_B, CAT_ROOT_OID, T_BTREE, T_FSTREE, recs, 0x40)  # virtual

    # ---- empty extent-reference and snapshot-metadata trees ----
    btree_node(img, EXTREF_B, EXTREF_B, PHYSICAL | T_BTREE, T_BLOCKREF, [], 0x50)
    btree_node(img, SNAPMETA_B, SNAPMETA_B, PHYSICAL | T_BTREE, T_SNAPMETA, [], 0x50)

    # ---- checkpoint map (mapping order must match physical slot order) ----
    cm = img.obj(DESC_BASE, DESC_BASE, PHYSICAL | T_CKPT_MAP)
    struct.pack_into("<II", cm, 0x20, 0x1, 4)        # LAST flag, 4 mappings
    for i, (oid, ptype, paddr) in enumerate((
            (REAPER_OID, T_REAPER, REAPER_B),
            (SPACEMAN_OID, T_SPACEMAN, SPACEMAN_B),
            (IP_FQ_OID, T_BTREE, IP_FQ_B),
            (MAIN_FQ_OID, T_BTREE, MAIN_FQ_B))):
        subtype = T_FREE_QUEUE if ptype == T_BTREE else 0
        struct.pack_into("<IIIIQQQ", cm, 0x28 + i * 40,
                         EPHEMERAL | ptype, subtype, BLOCK, 0, 0, oid, paddr)
    img.seal(DESC_BASE)

    # ---- container superblock: block 0 copy and checkpoint copy ----
    for bno in (0, DESC_BASE + 1):
        nx = img.obj(bno, NX_OID, EPHEMERAL | T_NXSB)
        nx[0x20:0x24] = b"NXSB"
        struct.pack_into("<IQ", nx, 0x24, BLOCK, BLOCK_COUNT)
        struct.pack_into("<Q", nx, 0x40, 0x2)         # incompat: VERSION2
        nx[0x48:0x58] = bytes(range(16))
        struct.pack_into("<QQ", nx, 0x58, 0x464, XID + 1)
        struct.pack_into("<II", nx, 0x68, DESC_BLOCKS, DATA_BLOCKS)
        struct.pack_into("<QQ", nx, 0x70, DESC_BASE, DATA_BASE)
        struct.pack_into("<II", nx, 0x80, 2, 4)                       # desc_next, data_next
        struct.pack_into("<IIII", nx, 0x88, 0, 2, 0, 4)               # desc/data index+len
        struct.pack_into("<QQQ", nx, 0x98, SPACEMAN_OID, MAIN_OMAP_B, REAPER_OID)
        struct.pack_into("<I", nx, 0xB4, 1)           # max_file_systems
        struct.pack_into("<Q", nx, 0xB8, VOL_OID)     # fs_oid[0]
        # Ephemeral-info entry 0: version 1, 4 structures, block count as apfsck expects.
        eph_blocks = 1 + (BLOCK_COUNT - 1) // 4544
        if eph_blocks == 2:
            eph_blocks = 3
        struct.pack_into("<Q", nx, 0x520, (eph_blocks << 32) | (4 << 16) | 1)
        img.seal(bno)

    data = img.render()
    if len(data) != BLOCK * BLOCK_COUNT:
        raise AssertionError("unexpected image size")
    dest.write_bytes(data)
    return dest


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit("usage: make-apfs-write-fixture.py <output.img> [label]")
    out = Path(sys.argv[1])
    out.parent.mkdir(parents=True, exist_ok=True)
    build(out, sys.argv[2] if len(sys.argv) == 3 else "TMCFIX")
    print(f"wrote {out} ({out.stat().st_size} bytes)")
