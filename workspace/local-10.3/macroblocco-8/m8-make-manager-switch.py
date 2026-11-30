"""Independent encoder fixture for actual ImageCache run-switch regression.
External output only. Ten distinct compressed runs, two per codec, one ISO.
"""
from pathlib import Path
import bz2,hashlib,lzma,lzfse,plistlib,struct,sys,zlib
p=Path(sys.argv[1]).resolve();assert p.is_relative_to('/var/tmp');p.mkdir(parents=True,exist_ok=True)
raw=Path(sys.argv[2]).read_bytes();assert len(raw)%512==0
encoders=[(0x80000004,lambda x:b''.join(bytes([127+len(x[j:j+128])])+x[j:j+128] for j in range(0,len(x),128))),(0x80000005,zlib.compress),(0x80000006,bz2.compress),(0x80000008,lambda x:lzma.compress(x,check=lzma.CHECK_CRC64)),(0x80000007,lzfse.compress)]
step=(len(raw)//512//10)*512;assert step>=131072
payload=bytearray();runs=[]
for j in range(10):
    at=j*step;plain=raw[at:at+step] if j<9 else raw[at:];kind,encode=encoders[j%5];encoded=encode(plain)
    runs.append(struct.pack('>IIQQQQ',kind,0,at//512,len(plain)//512,len(payload),len(encoded)));payload+=encoded
header=bytearray(204);struct.pack_into('>4sIQQQ',header,0,b'mish',1,0,len(raw)//512,0);struct.pack_into('>III',header,64,2,32,zlib.crc32(raw));struct.pack_into('>I',header,200,11)
table=bytes(header)+b''.join(runs)+struct.pack('>IIQQQQ',0xffffffff,0,len(raw)//512,0,0,0)
xml=plistlib.dumps({'resource-fork':{'blkx':[{'Data':table}]}});footer=bytearray(512);struct.pack_into('>4sIIIQQQQQII',footer,0,b'koly',4,512,1,0,0,len(payload),0,0,1,1);struct.pack_into('>III',footer,80,2,32,zlib.crc32(payload));struct.pack_into('>QQ',footer,216,len(payload),len(xml));struct.pack_into('>III',footer,352,2,32,zlib.crc32(table[72:76]));struct.pack_into('>IQ',footer,488,2,len(raw)//512)
(p/'switch.dmg').write_bytes(payload+xml+footer)
(p/'fixture.sha256').write_text(hashlib.sha256(raw).hexdigest()+'  oracle-ISO\n'+hashlib.sha256(payload+xml+footer).hexdigest()+'  switch.dmg\n')
