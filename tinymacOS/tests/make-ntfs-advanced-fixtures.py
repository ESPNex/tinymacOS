#!/usr/bin/env python3
"""Independent, authored FILE/USA/attribute-list/LZNT1 corpus, not Windows certification."""
import struct as S,sys
from pathlib import Path
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
R=8192;C=512;MFT=16*C
image=bytearray(4*1024*1024)
def p(b,o,f,*v):S.pack_into('<'+f,b,o,*v)
def resident(t,value,instance=0):
    b=bytearray((24+len(value)+7)//8*8);p(b,0,'II',t,len(b));p(b,14,'HIH',instance,len(value),24);b[24:24+len(value)]=value;return b
def data(low,high,mapping,size=0,valid=0,compressed=False,instance=3):
    b=bytearray((64+len(mapping)+7)//8*8);p(b,0,'II',0x80,len(b));b[8]=1;p(b,12,'HHQQHHIQQQ',int(compressed),instance,low,high,64,4 if compressed else 0,0,(high-low+1)*C,size,valid);b[64:64+len(mapping)]=mapping;return b
def filename(name,size):
    n=name.encode('utf-16le');v=bytearray(66+len(n));p(v,0,'Q',5|(1<<48));p(v,48,'Q',size);v[64]=len(n)//2;v[65]=1;v[66:]=n;return resident(0x30,v)
def entry(low,rid,instance):
    b=bytearray(32);p(b,0,'IHBBQQH',0x80,32,0,0,low,rid|(1<<48),instance);return b
def record(rid,attrs,flags=1,base=0):
    b=bytearray(R);b[:4]=b'FILE';p(b,4,'HH',48,R//C+1);p(b,16,'H',1);p(b,20,'HHIIQ',88,flags,0,R,base);at=88
    for a in attrs:b[at:at+len(a)]=a;at+=len(a)
    p(b,at,'II',0xffffffff,0);p(b,24,'I',at+8);p(b,48,'H',0xbeef)
    for j in range(1,R//C+1):b[48+j*2:50+j*2]=b[j*C-2:j*C];p(b,j*C-2,'H',0xbeef)
    image[MFT+rid*R:MFT+(rid+1)*R]=b
b=image;b[3:11]=b'NTFS    ';p(b,11,'H',C);b[13]=1;p(b,40,'QQ',len(b)//C,16);b[64]=(-13)&255;b[510:512]=b'\x55\xaa'
record(0,[data(0,511,bytes([0x12,0,2,16,0]),R*32,R*32)])
record(5,[],3)
# Compressed unit straddles DATA extent records (1 allocated + 15 sparse clusters).
record(16,[filename('compressed.bin',8192),resident(0x20,entry(0,16,3)+entry(8,17,4)),data(0,7,bytes([0x21,1,0xe8,3,0x01,7,0]),8192,8192,True)])
record(17,[data(8,15,bytes([1,8,0]),compressed=True,instance=4)],base=16|(1<<48))
encoded=b'\x03\xb0\x02A\xfc\x0f'+b'\x03\xb0\x02B\xfc\x0f'
image[1000*C:1000*C+len(encoded)]=encoded
# Ordinary DATA extents and initialized-length zero tail.
record(18,[filename('extents.bin',1800),resident(0x20,entry(0,18,3)+entry(2,19,4)),data(0,1,bytes([0x21,2,0xe9,3,0]),1800,1600)])
record(19,[data(2,3,bytes([0x21,2,0xeb,3,0]),instance=4)],base=18|(1<<48))
image[1001*C:1005*C]=bytes((i*17+23)&255 for i in range(4*C))
record(20,[filename('resident.bin',6000),resident(0x80,bytes((i*7+9)&255 for i in range(6000)))])
record(21,[filename('l'*100+'é.txt',4),resident(0x80,b'LONG')])
record(22,[filename('listed-resident.bin',6000),resident(0x20,entry(0,22,7)),resident(0x80,bytes((i*11+3)&255 for i in range(6000)),7)])
record(23,[],flags=0)
record(24,[filename('external-resident.bin',3500),resident(0x20,entry(0,25,8))])
record(25,[resident(0x80,bytes((i*13+5)&255 for i in range(3500)),8)],base=24|(1<<48))
# Named DATA streams: resident/nonresident, Unicode, listed extents and LZNT1.
# Insert the UTF-16 name before payload, updating offsets independently.
def named(attr,name):
    name=name.encode('utf-16le');head=64 if attr[8] else 24;extra=(len(name)+7)//8*8
    b=bytearray(attr[:head]+bytes(extra)+attr[head:]);p(b,4,'I',len(b));b[9]=len(name)//2;p(b,10,'H',head);b[head:head+len(name)]=name
    p(b,32 if b[8] else 20,'H',head+extra);return b
def named_entry(low,rid,instance,name):
    text=name.encode('utf-16le');b=bytearray((26+len(text)+7)//8*8);p(b,0,'IHBBQQH',0x80,len(b),len(text)//2,26,low,rid|(1<<48),instance);b[26:26+len(text)]=text;return b
record(26,[filename('streams.bin',4),resident(0x80,b'BASE',1),named(resident(0x80,bytes((j*19+7)&255 for j in range(6000)),2),'notes'),named(resident(0x80,b'UTF8_STREAM',3),'café☃'),named(data(0,3,bytes([0x21,4,0x4c,4,0]),1800,1600,instance=4),'raw')])
image[1100*C:1104*C]=bytes((j*29+31)&255 for j in range(4*C));record(27,[],flags=0)
record(28,[filename('listed-ads.bin',4),resident(0x20,entry(0,28,1)+named_entry(0,28,3,'parts')+named_entry(2,29,4,'parts')),resident(0x80,b'MAIN',1),named(data(0,1,bytes([0x21,2,0xe9,3,0]),1800,1600),'parts')])
record(29,[named(data(2,3,bytes([0x21,2,0xeb,3,0]),instance=4),'parts')],base=28|(1<<48))
record(30,[filename('compressed-ads.bin',4),resident(0x20,entry(0,30,1)+named_entry(0,30,3,'lz')+named_entry(8,31,4,'lz')),resident(0x80,b'ROOT',1),named(data(0,7,bytes([0x21,1,0xe8,3,0x01,7,0]),8192,8192,True),'lz')])
record(31,[named(data(8,15,bytes([1,8,0]),compressed=True,instance=4),'lz')],base=30|(1<<48))
(out/'advanced.ntfs').write_bytes(image)
# Fragmented $MFT itself: only the first 64 clusters are bootstrappable from
# record zero. Extension record 1 supplies the remaining logical MFT stream.
record(0,[resident(0x20,entry(0,0,3)+entry(64,1,4)),data(0,63,bytes([0x11,64,16,0]),R*32,R*32)])
record(1,[data(64,511,bytes([0x22,0xc0,1,0xb8,0x0b,0]),instance=4)],base=1<<48)
image[3000*C:(3000+448)*C]=image[MFT+64*C:MFT+512*C]
image[MFT+64*C:MFT+512*C]=bytes(448*C)
(out/'fragmented-mft.ntfs').write_bytes(image)
