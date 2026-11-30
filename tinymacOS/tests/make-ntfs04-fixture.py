#!/usr/bin/env python3
"""Authored NTFS image with a nonresident ATTRIBUTE_LIST split across FILE records."""
import struct as S
import sys
from pathlib import Path

out = Path(sys.argv[1]); out.mkdir(parents=True, exist_ok=True)
R, C = 8192, 512
MFT = 16 * C
image = bytearray(8 * 1024 * 1024)

def put(buf, off, fmt, *values):
    S.pack_into('<' + fmt, buf, off, *values)

def resident(kind, value, instance=0):
    buf = bytearray((24 + len(value) + 7) // 8 * 8)
    put(buf, 0, 'II', kind, len(buf)); put(buf, 14, 'HIH', instance, len(value), 24)
    buf[24:24 + len(value)] = value
    return buf

def named(attr, name):
    text = name.encode('utf-16le')
    extra = (len(text) + 7) // 8 * 8
    result = bytearray(attr[:24] + bytes(extra) + attr[24:])
    put(result, 4, 'I', len(result)); result[9] = len(text) // 2
    put(result, 10, 'H', 24); put(result, 20, 'H', 24 + extra)
    result[24:24 + len(text)] = text
    return result

def nonresident(kind, low, high, mapping, size, valid, instance, allocated=None):
    buf = bytearray((64 + len(mapping) + 7) // 8 * 8)
    put(buf, 0, 'II', kind, len(buf)); buf[8] = 1
    put(buf, 12, 'HHQQHHIQQQ', 0, instance, low, high, 64, 0, 0,
        allocated if allocated is not None else (high - low + 1) * C, size, valid)
    buf[64:64 + len(mapping)] = mapping
    return buf

def filename(name):
    text = name.encode('utf-16le')
    value = bytearray(66 + len(text))
    put(value, 0, 'Q', 5 | (1 << 48)); value[64] = len(text) // 2; value[65] = 1
    value[66:] = text
    return resident(0x30, value)

def attr_entry(kind, low, rid, instance, name=''):
    text = name.encode('utf-16le')
    length = (26 + len(text) + 7) // 8 * 8
    value = bytearray(length)
    put(value, 0, 'IHBBQQH', kind, length, len(text) // 2, 26 if text else 0,
        low, rid | (1 << 48), instance)
    value[26:26 + len(text)] = text
    return value

def record(rid, attrs, flags=1, base=0):
    buf = bytearray(R); buf[:4] = b'FILE'
    put(buf, 4, 'HH', 48, R // C + 1); put(buf, 16, 'H', 1)
    put(buf, 20, 'HHIIQ', 88, flags, 0, R, base)
    at = 88
    for attr in attrs:
        buf[at:at + len(attr)] = attr; at += len(attr)
    put(buf, at, 'II', 0xffffffff, 0); put(buf, 24, 'I', at + 8)
    put(buf, 48, 'H', 0xbeef)
    for sector in range(1, R // C + 1):
        buf[48 + sector * 2:50 + sector * 2] = buf[sector * C - 2:sector * C]
        put(buf, sector * C - 2, 'H', 0xbeef)
    image[MFT + rid * R:MFT + (rid + 1) * R] = buf

# Boot sector and a contiguous, initialized $MFT data stream covering records 0..127.
image[3:11] = b'NTFS    '
put(image, 11, 'H', C); image[13] = 1
put(image, 40, 'QQ', len(image) // C, 16); image[64] = (-13) & 255
image[510:512] = b'\x55\xaa'
record(0, [nonresident(0x80, 0, 2047, bytes([0x12, 0, 8, 16, 0]), 128 * R, 128 * R, 0)])
record(5, [], flags=3)
for unused in range(16, 40):
    record(unused, [], flags=0)

# The list has two 512-byte extents. Its entries span 576 bytes: the second
# ATTRIBUTE_LIST extent lives in FILE 41 and is reachable only through FILE 40's list.
# Thirteen DATA entries make the on-disk list larger than the first extent.
list_entries = [attr_entry(0x20, 0, 40, 1), attr_entry(0x20, 1, 41, 2),
                attr_entry(0x30, 0, 40, 0), attr_entry(0x80, 0, 40, 3)]
names = [f'ads{i:02d}' for i in range(12)]
for i, name in enumerate(names):
    list_entries.append(attr_entry(0x80, 0, 40, 4 + i, name))
list_bytes = b''.join(list_entries)
assert len(list_bytes) > C and len(list_bytes) <= 2 * C
list_bytes += bytes(2 * C - len(list_bytes))
image[7000 * C:7002 * C] = list_bytes

list_base = nonresident(0x20, 0, 0, bytes([0x21, 1, 0x58, 0x1b, 0]),
                        len(b''.join(list_entries)), len(b''.join(list_entries)), 1, allocated=2 * C)
list_extension = nonresident(0x20, 1, 1, bytes([0x21, 1, 0x59, 0x1b, 0]),
                             len(b''.join(list_entries)), len(b''.join(list_entries)), 2, allocated=2 * C)
attrs = [list_base, filename('multi-list.bin'), resident(0x80, b'ROOT', 3)]
for i, name in enumerate(names):
    attrs.append(named(resident(0x80, ('payload-' + name).encode(), 4 + i), name) if name != 'ads00'
                 else named(resident(0x80, b'NTFS04-CLOSED', 4 + i), name))
record(40, attrs)
record(41, [list_extension], base=40 | (1 << 48))
for unused in range(42, 128):
    record(unused, [], flags=0)
(out / 'ntfs04-multirecord.ntfs').write_bytes(image)
