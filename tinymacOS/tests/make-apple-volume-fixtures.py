#!/usr/bin/env python3
"""Authored structural HFS+/HFSX/APFS v2 fixtures. No product parser imports.
These exercise actual on-disk reader paths, not a formatter/fsck certification.
Layouts: Apple TN1150 and Apple File System Reference. No upstream reader code.
"""
from pathlib import Path
import struct,sys,zlib
p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True)
data=bytes((j*17+23)&255 for j in range(70123))
attr=struct.pack('<IIQ',0x636d7066,3,len(data))+zlib.compress(data)
compressed_resource=b''
# Test-only encoder: unchanged upstream MIT compressor, never a product API.
# Optional args are the shared-library filename and decmpfs carrier type.
if len(sys.argv)>2:
    import ctypes
    library=ctypes.CDLL(sys.argv[2]);kind=int(sys.argv[3]);assert kind in (13,14)
    encode=library.zbm_compress;encode.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)]
    def zbitmap(raw):
        n=ctypes.c_size_t();assert encode(None,0,raw,len(raw),ctypes.byref(n))==0
        output=ctypes.create_string_buffer(n.value);assert encode(output,n.value,raw,len(raw),ctypes.byref(n))==0
        return output.raw[:n.value]
    attr=struct.pack('<IIQ',0x636d7066,kind,len(data))
    if kind==13:attr+=zbitmap(data)
    else:
        chunks=[zbitmap(data[j:j+65536]) for j in range(0,len(data),65536)];offsets=[4*(len(chunks)+1)]
        for chunk in chunks:offsets.append(offsets[-1]+len(chunk))
        compressed_resource=struct.pack('<'+'I'*len(offsets),*offsets)+b''.join(chunks)
def be(b,off,fmt,*v):struct.pack_into('>'+fmt,b,off,*v)
def le(b,off,fmt,*v):struct.pack_into('<'+fmt,b,off,*v)
def hfork(size,start,count):
    b=bytearray(80);be(b,0,'Q',size);be(b,12,'III',count,start,count);return b
def hnode(records,kind,height,size=4096):
    b=bytearray(size);b[8]=kind&255;b[9]=height;be(b,10,'H',len(records));at=14
    for j,r in enumerate(records):be(b,size-2*(j+1),'H',at);b[at:at+len(r)]=r;at+=len(r)
    assert at<=size-2*(len(records)+1);be(b,size-2*(len(records)+1),'H',at);return b
def hheader(nonempty,comparison,count=1):
    h=bytearray(106);be(h,0,'HIIIIHHII',1 if nonempty else 0,1 if nonempty else 0,count if nonempty else 0,1 if nonempty else 0,1 if nonempty else 0,4096,516,2 if nonempty else 1,0);h[37]=comparison
    return hnode([h,bytes(128),b'\xc0'],1,0)
def hkey(parent,name):
    text=name.encode('utf-16-be');return struct.pack('>HIH',6+len(text),parent,len(text)//2)+text
def make_hfs(sensitive=False,links=False):
    image=bytearray(2*1024*1024);b=bytearray(512);be(b,0,'HHI',0x4858 if sensitive else 0x482b,5 if sensitive else 4,1<<8);be(b,40,'II',512,len(image)//512)
    b[192:272]=hfork(4096,8,8);b[272:352]=hfork(8192,16,16);b[352:432]=hfork(8192,40,16)
    image[1024:1536]=b;image[4096:8192]=hheader(False,0)
    image[8192:12288]=hheader(True,0xbc if sensitive else 0xcf,8)
    image[20480:24576]=hheader(True,0)
    nextblock=64
    def content(raw):
        nonlocal nextblock
        count=(len(raw)+511)//512;start=nextblock;image[start*512:start*512+len(raw)]=raw;nextblock+=count;return hfork(len(raw),start if count else 0,count)
    def folder(parent,name,id):
        v=bytearray(88);be(v,0,'H',1);be(v,8,'I',id);return hkey(parent,name)+v
    def file(parent,name,id,raw=b'',mode=0o100644,compressed=False):
        v=bytearray(248);be(v,0,'H',2);be(v,8,'I',id);be(v,42,'H',mode);v[41]=0x20 if compressed else 0;v[88:168]=content(raw)
        if compressed and compressed_resource:v[168:248]=content(compressed_resource)
        return hkey(parent,name)+v
    records=[folder(1,'Fixture',2),folder(2,'Documenti',13),file(2,'café.txt',11,data),file(2,'compressed',16,compressed=True),file(2,'empty',12),file(2,'link',15,'café.txt'.encode(),0o120777),file(13,'inside.txt',14,data),file(2,'hello.txt',17,b'APPLE_VOLUME_PROOF\n')]
    if links:
        records += [folder(2,'.HFS+ Private Directory Data\r',22),folder(22,'dir_456',23),file(23,'inside.txt',24,data)]
        link=bytearray(file(2,'TimeMachine',21));off=struct.unpack_from('>H',link)[0]+2;be(link,off+44,'I',456);link[off+48:off+56]=b'fdrpMACS';records.append(link)
    records.sort(key=lambda r:(struct.unpack_from('>I',r,2)[0],r[8:]));image[12288:16384]=hnode(records,-1,1)
    name='com.apple.decmpfs'.encode('utf-16-be');key=struct.pack('>HHIIH',12+len(name),0,16,0,len(name)//2)+name
    value=struct.pack('>IIII',0x10,0,0,len(attr))+attr
    image[24576:28672]=hnode([key+value],-1,1)
    return image
for name,cs in [('hfsplus.img',False),('hfsx.img',True)]:
    image=make_hfs(cs);(p/name).write_bytes(image)
(p/'hfs-directory-links.img').write_bytes(make_hfs(links=True))
image=make_hfs();be(image,1028,'I',0);(p/'hfs-dirty.img').write_bytes(image)
image=make_hfs();be(image,12288+4094,'H',4095);(p/'hfs-bad-node.img').write_bytes(image)

BLOCK=4096
# Fletcher-64 construction from the checksum definition, not reader code.
def seal(b):
    words=struct.unpack('<'+'I'*((len(b)-8)//4),b[8:]);mod=2**32-1
    a=sum(words)%mod;c=sum((len(words)-j)*v for j,v in enumerate(words))%mod
    lo=(-a-c)%mod;hi=(-a-lo)%mod;le(b,0,'II',lo,hi);return b
def obj(oid,kind,subtype=0):
    b=bytearray(BLOCK);le(b,8,'QQII',oid,1,kind,subtype);return b
def anode(oid,records,fixed=False,level=0,root=True,children=1):
    b=obj(oid,2 if root else 3,11 if fixed else 14);flags=(1 if root else 0)|(2 if level==0 else 0)|(4 if fixed else 0)
    stride=4 if fixed else 8;le(b,32,'HHIHH',flags,level,len(records),0,len(records)*stride)
    keybase=56+len(records)*stride;valbase=BLOCK-(40 if root else 0);kp=keybase;vp=valbase
    for j,(key,value) in enumerate(records):
        vp-=len(value);b[kp:kp+len(key)]=key;b[vp:vp+len(value)]=value
        if fixed:le(b,56+j*stride,'HH',kp-keybase,valbase-vp)
        else:le(b,56+j*stride,'HHHH',kp-keybase,len(key),valbase-vp,len(value))
        kp+=len(key)
    assert kp<=vp
    if root:le(b,BLOCK-40,'IIIIIIQQ',16,BLOCK,16 if fixed else 0,16 if fixed else 0,1024,2048,len(records),children)
    return seal(b)
def key(oid,kind):return struct.pack('<Q',oid|(kind<<60))
def inode(id,mode,size=0,compressed=False):
    b=bytearray(140 if size and not compressed else 92);le(b,8,'Q',id);le(b,80,'H',mode)
    if size and not compressed:le(b,92,'HHBBH',1,40,8,0,40);le(b,100,'QQ',size,((size+4095)//4096)*4096)
    if compressed:le(b,48,'Q',0x40000);le(b,68,'I',0x20);le(b,84,'Q',size)
    return key(id,3),b
def dentry(parent,name,id,directory=False):
    name=name.encode()+b'\0';k=key(parent,9)+struct.pack('<I',len(name))+name
    return k,struct.pack('<QQH',id,0,4 if directory else 8)
def xattr(id,name,data):
    name=name.encode()+b'\0';return key(id,4)+struct.pack('<H',len(name))+name,struct.pack('<HH',2,len(data))+data

def make_apfs(branch=False,profile=False):
    image=bytearray(BLOCK*256)
    def put(at,b):image[at*BLOCK:(at+1)*BLOCK]=seal(b)
    nx=obj(1,1);nx[32:36]=b'NXSB';le(nx,36,'IQ',BLOCK,256);le(nx,64,'Q',2);nx[72:88]=bytes(range(16));le(nx,104,'I',1);le(nx,112,'Q',1);le(nx,160,'Q',2);le(nx,180,'IQ',1,100);put(0,nx);put(1,nx)
    for physical,tree in [(2,3),(5,6)]:
        omap=obj(physical,11);le(omap,40,'I',0x40000002);le(omap,48,'Q',tree);put(physical,omap)
    put(3,anode(3,[(struct.pack('<QQ',100,1),struct.pack('<IIQ',0,BLOCK,4))],fixed=True))
    put(6,anode(6,[(struct.pack('<QQ',200,1),struct.pack('<IIQ',0,BLOCK,7))],fixed=True))
    vol=obj(100,13);vol[32:36]=b'APSB';le(vol,56,'Q',1);le(vol,116,'I',0x40000002);le(vol,128,'QQ',5,7);le(vol,264,'Q',1);vol[704:714]=b'Test APFS\0';put(4,vol)
    if profile:
        records=[inode(2,0o40755),inode(11,0o100644,len(data)),dentry(2,'hello.txt',11)]
        records.append((key(11,8)+struct.pack('<Q',0),struct.pack('<QQQ',((len(data)+4095)//4096)*BLOCK,16,0)))
        image[16*BLOCK:16*BLOCK+len(data)]=data
    else:
        records=[inode(2,0o40755),inode(11,0o100644,len(data)),inode(12,0o100644),inode(13,0o40755),inode(14,0o100644,len(data)),inode(15,0o120777),inode(16,0o100644,len(data),True),inode(17,0o100644,len(b'APPLE_VOLUME_PROOF\n'))]
        records += [dentry(2,'café.txt',11),dentry(2,'empty',12),dentry(2,'Documenti',13,True),dentry(2,'link',15),dentry(2,'compressed',16),dentry(13,'inside.txt',14),dentry(2,'hello.txt',17)]
        records += [xattr(15,'com.apple.fs.symlink','café.txt'.encode()),xattr(16,'com.apple.decmpfs',attr)]
        if compressed_resource:records.append(xattr(16,'com.apple.ResourceFork',compressed_resource))
        for id,start in [(11,16),(14,40)]:
            records.append((key(id,8)+struct.pack('<Q',0),struct.pack('<QQQ',((len(data)+4095)//4096)*BLOCK,start,0)));image[start*BLOCK:start*BLOCK+len(data)]=data
        records.append((key(17,8)+struct.pack('<Q',0),struct.pack('<QQQ',BLOCK,60,0)));image[60*BLOCK:60*BLOCK+len(b'APPLE_VOLUME_PROOF\n')]=b'APPLE_VOLUME_PROOF\n'
    records.sort(key=lambda r:(struct.unpack_from('<Q',r[0])[0]&((1<<60)-1),struct.unpack_from('<Q',r[0])[0]>>60,r[0][8:]))
    if not branch:put(7,anode(200,records))
    else:
        # Equal object/type primary fence: directory suffixes straddle nodes.
        split=4;parts=[records[:split],records[split:]];fences=[]
        for j,part in enumerate(parts):put(64+j,anode(201+j,part,root=False));fences.append((part[0][0],struct.pack('<Q',64+j)))
        put(7,anode(200,fences,level=1,children=3))
    return image
for branch in [False,True]:(p/('apfs-branch.img' if branch else 'apfs.img')).write_bytes(make_apfs(branch))
# The write-profile fixture is authored by the mkapfs-derived generator, so it is
# a structurally complete APFS v2 container (real checkpoint data area, NXSB type
# 0x80000001) that apfsck -cuw and fsapfsinfo both accept. The old synthetic
# `make_apfs(profile=True)` layout is kept below as the malformed-fixture source.
import runpy as _runpy
_profile = _runpy.run_path(str(Path(__file__).with_name('make-apfs-write-fixture.py')))
_profile['build'](p/'apfs-write-profile.img', 'Test APFS')
image=make_apfs();image[7*BLOCK+100]^=1;(p/'apfs-bad-checksum.img').write_bytes(image)
image=make_apfs();vol=bytearray(image[4*BLOCK:5*BLOCK]);le(vol,264,'Q',0);image[4*BLOCK:5*BLOCK]=seal(vol);(p/'apfs-encrypted.img').write_bytes(image)
image=make_apfs();node=bytearray(image[3*BLOCK:4*BLOCK]);le(node,28,'I',14);image[3*BLOCK:4*BLOCK]=seal(node);(p/'apfs-bad-omap-subtype.img').write_bytes(image)

image=make_apfs();vol=bytearray(image[4*BLOCK:5*BLOCK]);vol[704:960]=bytes(256);label=("界"*80).encode();vol[704:704+len(label)]=label;image[4*BLOCK:5*BLOCK]=seal(vol);(p/"apfs-long-label.img").write_bytes(image)

# Fragmented NX checkpoint descriptors: a multi-level fixed-key prange tree.
image=make_apfs()
def put_apfs(at,b):image[at*BLOCK:(at+1)*BLOCK]=seal(b)
nx=bytearray(image[:BLOCK]);le(nx,104,'I',0x80000002);le(nx,112,'Q',70);put_apfs(0,nx)
for block,logical,physical in [(71,0,74),(72,1,76)]:
    b=anode(block,[(struct.pack('<Q',logical),struct.pack('<QQ',physical,1))],fixed=True,root=False)
    put_apfs(block,b)
b=anode(70,[(struct.pack('<Q',0),struct.pack('<Q',71)),(struct.pack('<Q',1),struct.pack('<Q',72))],fixed=True,level=1,children=3)
le(b,BLOCK-40+8,'II',8,16);put_apfs(70,b)
put_apfs(74,nx);latest=bytearray(nx);le(latest,16,'Q',2);le(latest,180,'IQQ',2,0,100);put_apfs(76,latest)
(p/'apfs-checkpoint-tree.img').write_bytes(image)
# Self-cycle must fail even though every object checksum is correct.
b=bytearray(image[70*BLOCK:71*BLOCK]);vo=struct.unpack_from('<H',b,58)[0];le(b,BLOCK-40-vo,'Q',70);put_apfs(70,b)
(p/'apfs-checkpoint-cycle.img').write_bytes(image)
