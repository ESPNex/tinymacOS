#!/usr/bin/env python3
"""External, >128MiB decoded ISO in LZFSE UDIF, for retail responsiveness gates.
Encoder dependency: tests/requirements-image-stream.txt. No product encoder.
"""
from pathlib import Path
import hashlib,json,plistlib,struct,subprocess,sys,zlib,lzfse
p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True);src=p/'source';src.mkdir(exist_ok=True)
pattern=bytes((i*17+23)&255 for i in range(65536));sha=hashlib.sha256()
with (src/'bulk.bin').open('wb') as f:
    for _ in range(129*16):f.write(pattern);sha.update(pattern)
subprocess.run(['xorriso','-as','mkisofs','-quiet','-o',str(p/'long.iso'),str(src)],check=True)
raw=(p/'long.iso').read_bytes();assert len(raw)%512==0;encoded=lzfse.compress(raw)
h=bytearray(204);struct.pack_into('>4sIQQQ',h,0,b'mish',1,0,len(raw)//512,0);struct.pack_into('>III',h,64,2,32,zlib.crc32(raw));struct.pack_into('>I',h,200,2)
table=h+struct.pack('>IIQQQQ',0x80000007,0,0,len(raw)//512,0,len(encoded))+struct.pack('>IIQQQQ',0xffffffff,0,len(raw)//512,0,0,0)
xml=plistlib.dumps({'resource-fork':{'blkx':[{'Data':bytes(table)}]}})
footer=bytearray(512);struct.pack_into('>4sIIIQQQQQII',footer,0,b'koly',4,512,1,0,0,len(encoded),0,0,1,1);struct.pack_into('>III',footer,80,2,32,zlib.crc32(encoded));struct.pack_into('>QQ',footer,216,len(encoded),len(xml));struct.pack_into('>III',footer,352,2,32,zlib.crc32(table[72:76]));struct.pack_into('>IQ',footer,488,2,len(raw)//512)
image=encoded+xml+footer;(p/'long.dmg').write_bytes(image)
(p/'fixture.json').write_text(json.dumps({'decoded_iso_bytes':len(raw),'file_bytes':135266304,'file_sha256':sha.hexdigest(),'udif_sha256':hashlib.sha256(image).hexdigest(),'encoded_bytes':len(encoded)},indent=2)+'\n')
print((p/'fixture.json').read_text())
