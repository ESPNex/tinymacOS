#!/bin/bash
# Parser/checksum component gate. Not the final live/Recovery/installed M8 gate.
set -euo pipefail
cd "$(dirname "$0")/.."
D=$(mktemp -d /var/tmp/tmc-image-crc-XXXXXXXX)
trap 'rm -rf "$D"' EXIT
python3 tools/build-image-codecs.py "$D"
python3 - "$D" <<'PY'
from pathlib import Path
import bz2,ctypes,lzma,plistlib,struct,sys,zlib
p=Path(sys.argv[1]);cases=[]
libz=ctypes.CDLL('libz.so.1');libz.crc32_combine64.argtypes=[ctypes.c_ulong,ctypes.c_ulong,ctypes.c_longlong];libz.crc32_combine64.restype=ctypes.c_ulong
def zero_crc(n):
    result=0;chunk=zlib.crc32(b'\0');span=1
    while n:
        if n&1:result=libz.crc32_combine64(result,chunk,span)
        n>>=1
        if n:chunk=libz.crc32_combine64(chunk,chunk,span);span*=2
    return result

def mish(first,count,runs,crc):
    h=bytearray(204);struct.pack_into('>4sIQQQ',h,0,b'mish',1,first,count,0)
    struct.pack_into('>III',h,64,2,32,crc);struct.pack_into('>I',h,200,len(runs)+1)
    return bytes(h)+b''.join(struct.pack('>IIQQQQ',kind,0,at,n,off,size) for kind,at,n,off,size in runs)+struct.pack('>IIQQQQ',0xffffffff,0,count,0,0,0)
def resource(blocks):
    payload=b''.join(struct.pack('>I',len(block))+block for block in blocks)
    refs=bytearray();off=0
    for j,block in enumerate(blocks):refs+=struct.pack('>hHII',128+j,0xffff,off,0);off+=4+len(block)
    types=struct.pack('>H4sHH',0,b'blkx',len(blocks)-1,10)+refs
    at=256;map_at=at+len(payload);map_len=28+len(types)
    h=struct.pack('>IIII',at,map_at,len(payload),map_len)
    rmap=h+bytes(8)+struct.pack('>HH',28,map_len)+types
    return h+bytes(at-16)+payload+rmap

def container(name,data,blocks,sectors,syntax='xml',padding=0,mode='valid',pattern='pattern'):
    crcs=[struct.unpack_from('>I',b,72)[0] for b in blocks]
    if syntax=='resource':metadata=resource(blocks)
    else:
        obj={'resource-fork':{'blkx':[{'Data':b} for b in blocks]}}
        metadata=plistlib.dumps(obj,fmt=plistlib.FMT_BINARY if syntax=='binary' else plistlib.FMT_XML)
        if padding:metadata=metadata.replace(b'<plist',b' '*padding+b'<plist',1)
    footer=bytearray(512);struct.pack_into('>4sIIIQQQQQII',footer,0,b'koly',4,512,1,0,0,len(data),len(data) if syntax=='resource' else 0,len(metadata) if syntax=='resource' else 0,1,1)
    struct.pack_into('>III',footer,80,2,32,zlib.crc32(data))
    if syntax!='resource':struct.pack_into('>QQ',footer,216,len(data),len(metadata))
    struct.pack_into('>III',footer,352,2,32,zlib.crc32(b''.join(struct.pack('>I',c) for c in crcs)))
    struct.pack_into('>IQ',footer,488,2,sectors)
    image=data+metadata+footer
    (p/name).write_bytes(image);cases.append((name,mode,sectors*512,pattern,len(blocks)))
    return image

raw=bytes((j*17+23)&255 for j in range(1<<20));sectors=len(raw)//512
# ADC literal header is high bit + (literal count-1).
adc=b''.join(bytes((0x80+len(raw[j:j+128])-1,))+raw[j:j+128] for j in range(0,len(raw),128))
encoders={1:lambda x:x,0x80000004:lambda x:adc,0x80000005:zlib.compress,0x80000006:bz2.compress,0x80000007:lambda x:b'bvx-'+struct.pack('<I',len(x))+x+b'bvx$',0x80000008:lambda x:lzma.compress(x,format=lzma.FORMAT_XZ,check=lzma.CHECK_CRC64)}
for kind,encode in encoders.items():
    encoded=encode(raw);block=mish(0,sectors,[(kind,0,sectors,0,len(encoded))],zlib.crc32(raw));container(f'codec-{kind}.dmg',encoded,[block],sectors)
encoded=zlib.compress(raw);block=mish(0,sectors,[(0x80000005,0,sectors,0,len(encoded))],zlib.crc32(raw))
original=container('binary.dmg',encoded,[block],sectors,'binary')
container('resource.dmg',encoded,[block],sectors,'resource')
container('large-xml.dmg',encoded,[block],sectors,padding=17*1024*1024)
# Real Apple UDIFs exclude IGNORE runs from blkx CRC while ZERO participates.
# Cover all-IGNORE plus leading/interior/trailing IGNORE and explicit ZERO;
# readers still synthesize zero bytes for either type. Wrong inclusion fails.
block=mish(0,7,[(2,0,7,0,0)],0)
container('apple-ignore-only.dmg',b'',[block],7,pattern='zero')
runs=[(2,0,2,0,0),(1,2,1,0,512),(2,3,5,0,0),(0,8,2,0,0),(1,10,1,512,512),(2,11,3,0,0)]
logical=raw[:512]+bytes(1024)+raw[512:1024]
block=mish(0,14,runs,zlib.crc32(logical))
container('apple-ignore-mixed.dmg',raw[:1024],[block],14,pattern='zero')
wrong=mish(0,14,runs,zlib.crc32(bytes(1024)+raw[:512]+bytes(7*512)+raw[512:1024]+bytes(1536)))
container('bad-ignore-included.dmg',raw[:1024],[wrong],14,mode='verify-fail',pattern='zero')
blocks=[mish(j,1,[(0,0,1,0,0)],zero_crc(512)) for j in range(200)]
container('many-tables-zero.dmg',b'',blocks,200,'binary',pattern='zero')
count=20000;block=mish(0,count,[(0,j,1,0,0) for j in range(count)],zero_crc(count*512))
container('many-runs-zero.dmg',b'',[block],count,pattern='zero')
count=(17*1024**4)//512;block=mish(0,count,[(0,0,count,0,0)],zero_crc(count*512))
container('17tib-zero.dmg',b'',[block],count,pattern='zero')
size=129*1024*1024;compressor=zlib.compressobj();crc=0;encoded=bytearray();chunk=bytes((j*17+23)&255 for j in range(65536))
for at in range(0,size,len(chunk)):
    part=chunk[:min(len(chunk),size-at)];crc=zlib.crc32(part,crc);encoded+=compressor.compress(part)
encoded+=compressor.flush();block=mish(0,size//512,[(0x80000005,0,size//512,0,len(encoded))],crc)
container('129mib.dmg',encoded,[block],size//512)
# Corrupt separately: metadata checksum, encoded data CRC, logical CRC and codec trailer.
base=bytearray(original);base[-512+360]^=1;(p/'bad-master.dmg').write_bytes(base);cases.append(('bad-master.dmg','parse-fail',sectors*512,'pattern',1))
base=bytearray(original);base[0]^=1;(p/'bad-data.dmg').write_bytes(base);cases.append(('bad-data.dmg','verify-fail',sectors*512,'pattern',1))
encoded=zlib.compress(raw);wrong=mish(0,sectors,[(0x80000005,0,sectors,0,len(encoded))],zlib.crc32(raw)^1)
container('bad-logical.dmg',encoded,[wrong],sectors,mode='verify-fail')
encoded=encoded[:-1]+bytes((encoded[-1]^1,));block=mish(0,sectors,[(0x80000005,0,sectors,0,len(encoded))],zlib.crc32(raw))
container('bad-stream.dmg',encoded,[block],sectors,mode='verify-fail')
base=bytearray(original);struct.pack_into('>I',base,len(base)-512+80,99);(p/'unknown.dmg').write_bytes(base);cases.append(('unknown.dmg','unknown',sectors*512,'pattern',1))
cases.append(('many-tables-zero.dmg','oom',200*512,'zero',200))
(p/'cases.tsv').write_text(''.join('\t'.join(map(str,c))+'\n' for c in cases))
PY
for opt in -O1 -O2;do
 gcc "$opt" -g -fno-builtin -fno-pie -no-pie -fsanitize=address,undefined -fno-omit-frame-pointer -Iinclude -Iarch tests/image8_checksums_host.c storage/image8.c storage/image_checksums.c storage/image_codecs.c kernel/string.c "$D/k-image-codecs.o" -o "$D/check"
 while IFS=$'\t' read -r name mode size pattern tables;do
  echo "CASE $opt $name $mode"
  ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 UBSAN_OPTIONS=halt_on_error=1 "$D/check" "$D/$name" "$mode" "$size" "$pattern" "$tables"
 done < "$D/cases.tsv"
done
# Sanitizers instrument our parser/codec adapters. Pinned dependency objects
# are freestanding uninstrumented builds; this is not an all-upstream ASan claim.
