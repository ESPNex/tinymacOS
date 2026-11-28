#!/usr/bin/env python3
"""Independent bulk-file ISO/UDIF fixtures for actual filesystem/cursor reads.
Test-only encoder dependency: Python lzfse==0.4.2, never linked into product.
"""
from pathlib import Path
import bz2,hashlib,lzma,plistlib,struct,subprocess,sys,zlib,lzfse
p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True);source=p/'source';source.mkdir(exist_ok=True)
pattern=hashlib.shake_256(b'M8.3b volume independent fixture').digest(65536)
(p/'pattern.bin').write_bytes(pattern);data=pattern*64;(source/'bulk.bin').write_bytes(data)
def iso(source,target):
    subprocess.run(['xorriso','-as','mkisofs','-quiet','-o',str(target),str(source)],check=True)
    raw=target.read_bytes();assert len(raw)%512==0;return raw
raw=iso(source,p/'bulk.iso')
def udif(raw,name,kind,encode):
    encoded=encode(raw);h=bytearray(204);struct.pack_into('>4sIQQQ',h,0,b'mish',1,0,len(raw)//512,0)
    struct.pack_into('>III',h,64,2,32,zlib.crc32(raw));struct.pack_into('>I',h,200,2)
    table=h+struct.pack('>IIQQQQ',kind,0,0,len(raw)//512,0,len(encoded))+struct.pack('>IIQQQQ',0xffffffff,0,len(raw)//512,0,0,0)
    xml=plistlib.dumps({'resource-fork':{'blkx':[{'Data':bytes(table)}]}})
    footer=bytearray(512);struct.pack_into('>4sIIIQQQQQII',footer,0,b'koly',4,512,1,0,0,len(encoded),0,0,1,1)
    struct.pack_into('>III',footer,80,2,32,zlib.crc32(encoded));struct.pack_into('>QQ',footer,216,len(encoded),len(xml))
    struct.pack_into('>III',footer,352,2,32,zlib.crc32(table[72:76]));struct.pack_into('>IQ',footer,488,2,len(raw)//512)
    image=encoded+xml+footer;(p/name).write_bytes(image);return image
encoders={'adc':(0x80000004,lambda x:b''.join(bytes((0x80+len(x[j:j+128])-1,))+x[j:j+128] for j in range(0,len(x),128))),'zlib':(0x80000005,zlib.compress),'bzip':(0x80000006,bz2.compress),'xz':(0x80000008,lambda x:lzma.compress(x,check=lzma.CHECK_CRC64)),'lzfse':(0x80000007,lzfse.compress)}
for name,(kind,encode) in encoders.items():udif(raw,name+'.dmg',kind,encode)
nested=p/'nested-source';nested.mkdir(exist_ok=True)
inner=(p/'lzfse.dmg').read_bytes();(nested/'inner.dmg').write_bytes(inner)
bad=bytearray(inner);bad[0]^=1;(nested/'bad.dmg').write_bytes(bad)
udif(iso(nested,p/'nested.iso'),'nested.dmg',0x80000005,zlib.compress)
(p/'bulk.sha256').write_text(hashlib.sha256(data).hexdigest()+'\n')
