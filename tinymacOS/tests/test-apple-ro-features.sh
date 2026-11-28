#!/bin/bash
# Component development checks only. This does NOT close final M8 acceptance.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-apple-ro-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
python3 tools/build-image-codecs.py "$D"
python3 - "$D" <<'PY'
from pathlib import Path
import struct,sys,zlib
p=Path(sys.argv[1]);data=bytes((i*17+23)&255 for i in range(70123))
def lzvn(raw):
    result=bytearray()
    for at in range(0,len(raw),271):
        part=raw[at:at+271]
        result+=bytes((0xe0,len(part)-16)) if len(part)>=16 else bytes((0xe0+len(part),))
        result+=part
    return bytes(result)+b'\x06'+bytes(7)
def encode(kind,raw):
    if kind==1:return raw
    if kind==3:return zlib.compress(raw)
    if kind==7:return lzvn(raw)
    if kind==9:return b'\xcc'+raw
    if kind==11:return b'bvx-'+struct.pack('<I',len(raw))+raw+b'bvx$'
    if kind==13:
        result=b'ZBM\x09'
        for at in range(0,len(raw),32768):
            part=raw[at:at+32768]
            result+=(len(part)+6).to_bytes(3,'little')+len(part).to_bytes(3,'little')+part
        return result+b'\x06'+bytes(5)
    raise AssertionError(kind)
for kind in [1,3,4,7,8,9,10,11,12,13,14]:
    attr=struct.pack('<IIQ',0x636d7066,kind,len(data));resource=b''
    if kind in [1,3,7,9,11,13]:attr+=encode(kind,data)
    else:
        chunks=[encode(3 if kind==4 else kind-1,data[n:n+65536]) for n in range(0,len(data),65536)]
        if kind==4:
            tablebase=260;offset=4+8*len(chunks);table=struct.pack('<I',len(chunks))
            for chunk in chunks:table+=struct.pack('<II',offset,len(chunk));offset+=len(chunk)
            payload=table+b''.join(chunks);data_area=struct.pack('>I',len(payload))+payload
            resource=struct.pack('>IIII',256,256+len(data_area),len(data_area),0)+bytes(240)+data_area
        else:
            offsets=[4*(len(chunks)+1)]
            for chunk in chunks:offsets.append(offsets[-1]+len(chunk))
            resource=struct.pack('<'+'I'*len(offsets),*offsets)+b''.join(chunks)
    (p/f'{kind}.attr').write_bytes(attr);(p/f'{kind}.rsrc').write_bytes(resource)
PY
for mode in normal sanitized;do
 flags=();[[ $mode != sanitized ]] || flags=(-fsanitize=address,undefined -fno-omit-frame-pointer)
 gcc -O1 -g -fno-builtin -no-pie -Iinclude -Iarch "${flags[@]}" tests/apple_ro_features_host.c storage/apple_unicode.c storage/apple_compression.c storage/image_codecs.c storage/image_checksums.c kernel/string.c "$D/k-image-codecs.o" -o "$D/$mode"
 "$D/$mode" "$D"
done
# Codec dependency objects above use their pinned freestanding build flags;
# the sanitized pass instruments our adapters, not upstream vendor objects.
