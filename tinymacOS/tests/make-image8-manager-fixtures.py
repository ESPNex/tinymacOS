#!/usr/bin/env python3
"""Independent disposable ISO-in-UDIF fixtures, not product encoder code."""
from pathlib import Path
import bz2,lzma,plistlib,struct,sys,zlib
p=Path(sys.argv[1]);raw=(p/'test.iso').read_bytes();assert len(raw)%512==0
cases=[('test.iso','raw')]
def table(first,count,kind,offset,encoded,plain):
    h=bytearray(204);struct.pack_into('>4sIQQQ',h,0,b'mish',1,first,count,0)
    struct.pack_into('>III',h,64,2,32,zlib.crc32(plain));struct.pack_into('>I',h,200,2)
    return bytes(h)+struct.pack('>IIQQQQ',kind,0,0,count,offset,len(encoded))+struct.pack('>IIQQQQ',0xffffffff,0,count,0,0,0)
def save(name,payload,tables,mode='valid',binary=False):
    xml=plistlib.dumps({'resource-fork':{'blkx':[{'Data':t} for t in tables]}},fmt=plistlib.FMT_BINARY if binary else plistlib.FMT_XML)
    footer=bytearray(512);struct.pack_into('>4sIIIQQQQQII',footer,0,b'koly',4,512,1,0,0,len(payload),0,0,1,1)
    struct.pack_into('>III',footer,80,2,32,zlib.crc32(payload));struct.pack_into('>QQ',footer,216,len(payload),len(xml))
    master=zlib.crc32(b''.join(t[72:76] for t in tables));struct.pack_into('>III',footer,352,2,32,master)
    struct.pack_into('>IQ',footer,488,2,len(raw)//512)
    image=payload+xml+footer;(p/name).write_bytes(image);cases.append((name,mode));return image
encoders={1:lambda x:x,0x80000004:lambda x:b''.join(bytes((0x80+len(x[j:j+128])-1,))+x[j:j+128] for j in range(0,len(x),128)),0x80000005:zlib.compress,0x80000006:bz2.compress,0x80000007:lambda x:b'bvx-'+struct.pack('<I',len(x))+x+b'bvx$',0x80000008:lambda x:lzma.compress(x,check=lzma.CHECK_CRC64)}
for kind,encode in encoders.items():
    encoded=encode(raw);image=save(f'kind{kind}.dmg',encoded,[table(0,len(raw)//512,kind,0,encoded,raw)])
    if kind==0x80000005:
        (p/'normal.dmg').write_bytes(image)
        bad=bytearray(image);bad[0]^=1;(p/'corrupt.dmg').write_bytes(bad);cases.append(('corrupt.dmg','corrupt'))
        bad=bytearray(image);struct.pack_into('>I',bad,len(bad)-512+80,99);(p/'unknown.dmg').write_bytes(bad);cases.append(('unknown.dmg','unknown'))
        save('binary.dmg',encoded,[table(0,len(raw)//512,kind,0,encoded,raw)],binary=True)
tables=[table(at//512,len(raw[at:at+512])//512,1,at,raw[at:at+512],raw[at:at+512]) for at in range(0,len(raw),512)]
save('many.dmg',raw,tables,binary=True)
with (p/'large.img').open('wb') as f:f.write(raw);f.truncate(129*1024*1024)
cases.append(('large.img','raw'))
(p/'manager-cases.tsv').write_text(''.join(name+'\t'+mode+'\n' for name,mode in cases))
