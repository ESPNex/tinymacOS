#!/usr/bin/env python3
"""Authored segmented UDIF and fork-preserving MacBinary NDIF, from independent ISO."""
from pathlib import Path
import base64,struct as S,sys,zlib,binascii
p=Path(sys.argv[1]);iso=(p/'test.iso').read_bytes();sectors=len(iso)//512

def resource(kind,payload):
    data=S.pack('>I',len(payload))+payload;m=bytearray(50)
    S.pack_into('>HH',m,24,28,50);S.pack_into('>H',m,28,0);m[30:34]=kind
    S.pack_into('>HH',m,34,0,10);S.pack_into('>hH',m,38,128,0xffff)
    h=S.pack('>IIII',256,256+len(data),len(data),len(m));m[:16]=h
    return h+bytes(240)+data+m

def table(encoded):
    h=bytearray(204);S.pack_into('>4sIQQQ',h,0,b'mish',1,0,sectors,0)
    S.pack_into('>III',h,64,2,32,zlib.crc32(iso));S.pack_into('>I',h,200,2)
    return bytes(h)+S.pack('>IIQQQQ',0x80000005,0,0,sectors,0,len(encoded))+S.pack('>IIQQQQ',0xffffffff,0,sectors,0,0,0)
encoded=zlib.compress(iso);m=table(encoded);xml=b'<plist><dict><key>resource-fork</key><dict><key>blkx</key><array><dict><key>Data</key><data>'+base64.b64encode(m)+b'</data></dict></array></dict></dict></plist>'
import plistlib
binary=plistlib.dumps({'resource-fork':{'blkx':[{'Data':m}]}},fmt=plistlib.FMT_BINARY)
for stem,meta_part in [('set-first',0),('set-last',2),('legacy',0),('set-resource',1),('set-binary',2)]:
    cuts=[0,len(encoded)//3,2*len(encoded)//3,len(encoded)];running=0
    for j in range(3):
        fork=encoded[cuts[j]:cuts[j+1]];prefix=bytes(13+j*7)
        descriptor=resource(b'blkx',m) if stem=='set-resource' else binary if stem=='set-binary' else xml
        meta=descriptor if j==meta_part else b'';h=bytearray(512)
        S.pack_into('>4sIIIQQQQQII',h,0,b'koly',4,512,1,running,len(prefix),len(fork),0,0,j+1,3)
        h[64:80]=b'KNOWN-SET-ID-001';S.pack_into('>III',h,80,2,32,zlib.crc32(fork));S.pack_into('>QQ',h,216,len(prefix)+len(fork) if meta else 0,len(meta))
        if meta:
            S.pack_into('>III',h,352,2,32,zlib.crc32(S.pack('>I',zlib.crc32(iso))))
            if stem=='set-resource':S.pack_into('>QQ',h,40,len(prefix)+len(fork),len(meta));S.pack_into('>QQ',h,216,0,0)
        S.pack_into('>Q',h,492,sectors);running+=len(fork)
        name=f'{stem}.{j+1:03}.dmg' if stem=='legacy' else f'{stem}.dmg' if j==0 else f'{stem}.{j+1:03}.dmgpart'
        (p/name).write_bytes(prefix+fork+meta+h)
# MacBinary II (CRC16), bcem table in a conventional resource fork.
for mode in ('raw','adc'):
    if mode=='raw':fork=iso;entries=[(0,2,0,len(fork))]
    else:
        assert not any(iso[:32768]);tail=iso[32768:];fork=b''.join(bytes([0x80+len(tail[k:k+128])-1])+tail[k:k+128] for k in range(0,len(tail),128));entries=[(0,0,0,0),(64,0x83,0,len(fork))]
    h=bytearray(128);S.pack_into('>H',h,0,11);S.pack_into('>III',h,68,sectors,sectors,0);S.pack_into('>I',h,124,len(entries)+1)
    def chunk(start,kind,off,n):return start.to_bytes(3,'big')+bytes([kind])+S.pack('>II',off,n)
    bcem=bytes(h)+b''.join(chunk(*e) for e in entries)+chunk(sectors,255,0,0);rsrc=resource(b'bcem',bcem)
    mb=bytearray(128);mb[1]=7;mb[2:9]=b'Fixture';mb[65:69]=b'dImg';mb[69:73]=b'dCpy';S.pack_into('>II',mb,83,len(fork),len(rsrc));mb[122]=129;mb[123]=129;S.pack_into('>H',mb,124,binascii.crc_hqx(mb[:124],0))
    (p/f'ndif-{mode}.bin').write_bytes(mb+fork+bytes((-len(fork))%128)+rsrc)
    # Independent envelope layouts: I has no version or CRC; III has mBIN.
    for version in (1,3):
        header=bytearray(mb)
        if version==1:header[99:128]=bytes(29)
        else:
            header[102:106]=b'mBIN';header[122]=130
            S.pack_into('>H',header,124,binascii.crc_hqx(header[:124],0))
        (p/f'ndif-{mode}-macbinary{version}.bin').write_bytes(header+fork+bytes((-len(fork))%128)+rsrc)
    secondary=bytearray(mb);S.pack_into('>H',secondary,120,17);S.pack_into('>H',secondary,124,binascii.crc_hqx(secondary[:124],0))
    (p/f'ndif-{mode}-secondary.bin').write_bytes(secondary+b'SECONDARY_HEADER!'+bytes(111)+fork+bytes((-len(fork))%128)+rsrc)
    if mode=='raw':
        original=(p/'ndif-raw-macbinary1.bin').read_bytes()
        for label,at,value in [('reserved',110,1),('bounds',87,255),('map',128+((len(fork)+127)//128)*128+256+4,255)]:
            bad=bytearray(original);bad[at]=value;(p/f'ndif-macbinary1-bad-{label}.bin').write_bytes(bad)
        bad=bytearray(mb+fork+bytes((-len(fork))%128)+rsrc);bad[124]^=1
        (p/'ndif-macbinary-modern-bad-crc.bin').write_bytes(bad)
    # AppleSingle v1/v2, forks in both physical orders, no MacBinary padding.
    for version in (1,2):
        first,second=(fork,rsrc) if version==1 else (rsrc,fork)
        ids=(1,2) if version==1 else (2,1)
        entries=S.pack('>III',ids[0],50,len(first))+S.pack('>III',ids[1],50+len(first),len(second))
        single=S.pack('>II16sH',0x51600,version<<16,bytes(16),2)+entries+first+second
        (p/f'ndif-{mode}-single{version}.bin').write_bytes(single)
        if mode=='raw' and version==2:
            for label,offset,value in [('duplicate',38,2),('overlap',42,50),('bounds',42,len(single)+1),('version',4,0x30000)]:
                bad=bytearray(single);S.pack_into('>I',bad,offset,value)
                (p/f'ndif-single-bad-{label}.bin').write_bytes(bad)


# AppleDouble sidecars are selected explicitly; matching ordinary file owns data.
for mode in ('raw','adc'):
    mb=(p/f'ndif-{mode}.bin').read_bytes();dn,rn=S.unpack_from('>II',mb,83);fork=mb[128:128+dn];rsrc=mb[128+((dn+127)//128)*128:][:rn]
    for version in (1,2):
        stem=f'double-{mode}-v{version}.img';header=S.pack('>II16sH',0x51607,version<<16,bytes(16),2)
        side=header+S.pack('>III',9,50,32)+S.pack('>III',2,82,len(rsrc))+bytes(32)+rsrc
        (p/stem).write_bytes(fork);(p/('._'+stem)).write_bytes(side)
        if mode=='raw' and version==2:
            for label,offset,value in [('version',4,0x30000),('duplicate',26,2),('data-entry',26,1),('bounds',42,len(side)+1),('overlap',42,50),('map',82+4,len(side)+1)]:
                name=f'double-bad-{label}.img';bad=bytearray(side);S.pack_into('>I',bad,offset,value);(p/('._'+name)).write_bytes(bad);(p/name).write_bytes(fork)
            (p/'._double-missing.img').write_bytes(side)
