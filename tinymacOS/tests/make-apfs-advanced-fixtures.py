#!/usr/bin/env python3
"""Independent authored layouts, Apple File System Reference. Not Apple media."""
from pathlib import Path
import runpy,sys,struct,hashlib
out=Path(sys.argv[1]);g=runpy.run_path(str(Path(__file__).with_name('make-apple-volume-fixtures.py')))
globals().update({k:v for k,v in g.items() if k in ['make_apfs','anode','obj','seal','le','inode','key','xattr','BLOCK']})
def records(b):
    flags,level,n,at,length=struct.unpack_from('<HHIHH',b,32);kb=56+at+length;vb=len(b)-(40 if flags&1 else 0);rs=[]
    for j in range(n):
        ko,kn,vo,vn=struct.unpack_from('<HHHH',b,56+at+j*8);rs.append((bytes(b[kb+ko:kb+ko+kn]),bytes(b[vb-vo:vb-vo+vn])))
    return rs
def sort(rs):return sorted(rs,key=lambda r:(struct.unpack_from('<Q',r[0])[0]&((1<<60)-1),struct.unpack_from('<Q',r[0])[0]>>60,r[0][8:]))
def put(im,at,b):im[at*BLOCK:(at+1)*BLOCK]=seal(bytearray(b))
def block(im,at):return bytearray(im[at*BLOCK:(at+1)*BLOCK])
def save(name,im): (out/(name+'.img')).write_bytes(im)
# Sealed metadata, all four documented SHA-2 variants, leaf and hashed branch.
for typ,alg in [(1,'sha256'),(2,'sha512_256'),(3,'sha384'),(4,'sha512')]:
 for branch in [False,True]:
    im=make_apfs();rs=records(block(im,7));ex=[];fs=[]
    for k,v in rs:
        raw=struct.unpack_from('<Q',k)[0]
        if raw>>60==8:ex.append((struct.pack('<QQ',raw&((1<<60)-1),struct.unpack_from('<Q',k,8)[0]),v[:16]))
        else:fs.append((k,v))
    ex.sort(key=lambda r:struct.unpack('<QQ',r[0]));fext=anode(91,ex,True);le(fext,28,'I',31);put(im,91,fext)
    def digest(b):return hashlib.new(alg,b).digest()
    def nh(b):b=bytearray(b);b[:32]=bytes(32);le(b,32,'H',struct.unpack_from('<H',b,32)[0]|16|8);return b
    if branch:
        children=[]
        for j,part in enumerate([fs[:4],fs[4:]]):
            b=nh(anode(201+j,part,root=False));im[(64+j)*BLOCK:(65+j)*BLOCK]=b;children.append((part[0][0],struct.pack('<Q',64+j-7)+digest(b).ljust(64,b'\0')))
        root=nh(anode(200,children,level=1,children=3))
    else:root=nh(anode(200,fs))
    le(root,BLOCK-40,'I',0x190);im[7*BLOCK:8*BLOCK]=root
    meta=obj(300,30);le(meta,32,'IIIIQ',1,0,typ,120,0);h=digest(root);meta[120:120+len(h)]=h;put(im,90,meta)
    put(im,6,anode(6,[(struct.pack('<QQ',200,1),struct.pack('<IIQ',0,BLOCK,7)),(struct.pack('<QQ',300,1),struct.pack('<IIQ',0,BLOCK,90))],True))
    vol=block(im,4);le(vol,56,'Q',33);le(vol,964,'H',1);le(vol,1024,'QQI',300,91,0x40000002);put(im,4,vol)
    name=f'apfs-sealed-{typ}'+('-branch' if branch else '');save(name,im)
    if not branch:
        virt=bytearray(im);v=block(virt,4);le(v,116,'I',2);le(v,136,'Q',200);put(virt,4,v)
        r=block(virt,7);le(r,BLOCK-40,'I',0x180);virt[7*BLOCK:8*BLOCK]=r
        m=block(virt,90);m[120:120+len(h)]=digest(r);put(virt,90,m)
        om=anode(6,[(struct.pack('<QQ',200,1),struct.pack('<IIQ',8,BLOCK,7)),(struct.pack('<QQ',300,1),struct.pack('<IIQ',0,BLOCK,90))],True);put(virt,6,om);save(name+'-virtual',virt)
    bad=bytearray(im);bad[(64 if branch else 7)*BLOCK+110]^=1;save(name+'-bad',bad)
    if typ==1 and not branch:
        bad=bytearray(im);b=block(bad,90);le(b,36,'I',1);put(bad,90,b);save('apfs-sealed-broken-bad',bad)
        bad=bytearray(im);b=block(bad,91);le(b,28,'I',14);put(bad,91,b);save('apfs-fext-bad',bad)
# Physical snapshot superblock, not OMAP lookup. Distinct hello file data.
im=make_apfs()
for at in [0,1]:b=block(im,at);le(b,16,'Q',2);put(im,at,b)
vol=block(im,4);vol[240:256]=bytes(range(1,17));le(vol,124,'I',0x40000002);le(vol,152,'Q',80);put(im,4,vol)
sv=bytearray(vol);le(sv,136,'Q',81);le(sv,152,'Q',0);put(im,83,sv)
rs=records(block(im,7));rs=[(k,struct.pack('<QQQ',4096,82,0) if k==key(17,8)+bytes(8) else v) for k,v in rs];put(im,81,anode(200,rs));im[82*BLOCK:82*BLOCK+19]=b'SNAPSHOT_OLD_PROOF\n'
name=b'Before update\0';val=struct.pack('<QQQQQIIH',0,83,0,0,0,0,0,len(name))+name
snap=anode(80,[(key(1,1),val),(key((1<<60)-1,11)+struct.pack('<H',len(name))+name,struct.pack('<Q',1))]);le(snap,28,'I',16);put(im,80,snap);save('apfs-snapshot',im)
bad=bytearray(im);b=block(bad,83);b[240]^=1;put(bad,83,b);save('apfs-snapshot-uuid-bad',bad)
# Explicit System/Data volume group and actual xattr target path.
im=make_apfs();group=bytes(range(1,17))
for at in [0,1]:b=block(im,at);le(b,180,'IQQ',2,100,101);put(im,at,b)
put(im,3,anode(3,[(struct.pack('<QQ',100,1),struct.pack('<IIQ',0,BLOCK,4)),(struct.pack('<QQ',101,1),struct.pack('<IIQ',0,BLOCK,84))],True))
v=block(im,4);le(v,40,'Q',16);le(v,964,'H',1);v[1008:1024]=group;put(im,4,v)
dv=bytearray(v);le(dv,8,'Q',101);le(dv,964,'H',64);le(dv,128,'QQ',85,87);dv[704:960]=bytes(256);dv[704:714]=b'Test Data\0';put(im,84,dv)
o=obj(85,11);le(o,40,'I',0x40000002);le(o,48,'Q',86);put(im,85,o);put(im,86,anode(86,[(struct.pack('<QQ',200,1),struct.pack('<IIQ',0,BLOCK,87))],True));put(im,87,block(im,7))
rs=records(block(im,7));changed=[]
for k,v in rs:
    if k==key(13,3):v=bytearray(v);le(v,68,'I',0x800000)
    changed.append((k,v))
changed.append(xattr(13,'com.apple.fs.firmlink',b'Documenti\0'));put(im,7,anode(200,sort(changed)));save('apfs-firmlink',im)
bad=bytearray(im);v=block(bad,84);v[1008]^=1;put(bad,84,v);save('apfs-firmlink-group-bad',bad)
print('PASS authored advanced APFS fixtures generated')
# Multi-level fext: normal/sparse address-space keys, repeated-path guard.
im=bytearray((out/'apfs-sealed-1.img').read_bytes());ex=[]
# fext node uses fixed TOC; decode independently for this fixture rewrite.
b=block(im,91);n=struct.unpack_from('<I',b,36)[0];kb=56+4*n;vb=BLOCK-40
for j in range(n):
    ko,vo=struct.unpack_from('<HH',b,56+j*4);ex.append((bytes(b[kb+ko:kb+ko+16]),bytes(b[vb-vo:vb-vo+16])))
fences=[]
for j,part in enumerate([ex[:1],ex[1:]]):
    node=anode(92+j,part,True,root=False);le(node,28,'I',31);put(im,92+j,node);fences.append((part[0][0],struct.pack('<Q',92+j)))
r=anode(91,fences,True,level=1,children=3);le(r,28,'I',31);put(im,91,r);save('apfs-sealed-1-fextbranch',im)
bad=bytearray(im);r=block(bad,91);vo=struct.unpack_from('<H',r,58)[0];le(r,BLOCK-40-vo,'Q',91);put(bad,91,r);save('apfs-sealed-1-fextcycle-bad',bad)
# Same firmlink target through a streamed (rather than inline) xattr.
im=bytearray((out/'apfs-firmlink.img').read_bytes());rs=records(block(im,7));target=b'Documenti\0';updated=[]
for k,v in rs:
    if k==xattr(13,'com.apple.fs.firmlink',b'')[0]:v=struct.pack('<HHQQQQQQ',1,48,95,len(target),BLOCK,0,0,0)
    updated.append((k,v))
updated.append((key(95,8)+bytes(8),struct.pack('<QQQ',BLOCK,96,0)));put(im,7,anode(200,sort(updated)));im[96*BLOCK:96*BLOCK+len(target)]=target;save('apfs-firmlink-stream',im)
# Two matching Data volumes must not pick a partner according to slot order.
im=bytearray((out/'apfs-firmlink.img').read_bytes())
for at in [0,1]:b=block(im,at);le(b,180,'IQQQ',3,100,101,102);put(im,at,b)
put(im,3,anode(3,[(struct.pack('<QQ',id,1),struct.pack('<IIQ',0,BLOCK,phys)) for id,phys in [(100,4),(101,84),(102,88)]],True))
b=block(im,84);le(b,8,'Q',102);put(im,88,b);save('apfs-firmlink-ambiguous-bad',im)
print('PASS fext branch/cycle, streamed firmlink and ambiguous group layouts')
