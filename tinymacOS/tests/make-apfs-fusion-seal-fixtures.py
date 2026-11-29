#!/usr/bin/env python3
"""Original independent authored Fusion/pinned-seal fixtures, NOT macOS media."""
from pathlib import Path
import runpy,sys,struct,hashlib
out=Path(sys.argv[1]);g=runpy.run_path(str(Path(__file__).with_name('make-apfs-advanced-fixtures.py')))
globals().update({k:v for k,v in g.items() if k in ['make_apfs','anode','obj','seal','le','inode','key','xattr','BLOCK','put','block','records','sort','save']})
M=0x4000000000000000//BLOCK
# Each physical file is 1MiB; the virtual address gap is never allocated.
for mode in ['dirty','clean','empty']:
    main=make_apfs();tier=bytearray(len(main));rs=records(block(main,7));new=[]
    for k,v in rs:
        if k==key(11,8)+bytes(8):v=struct.pack('<QQQ',18*BLOCK,M+16,0)
        if k==key(17,8)+bytes(8):v=struct.pack('<QQQ',BLOCK,M+60,0)
        new.append((k,v))
    root=anode(200,new);put(tier,7,root);vol=block(main,4);le(vol,136,'Q',M+7);put(main,4,vol)
    tier[16*BLOCK:34*BLOCK]=main[16*BLOCK:34*BLOCK];tier[60*BLOCK:61*BLOCK]=main[60*BLOCK:61*BLOCK]
    cached=[]
    if mode!='empty':
        for logical,physical,count in [(20,110,2),(60,100,1)]:
            main[physical*BLOCK:(physical+count)*BLOCK]=tier[logical*BLOCK:(logical+count)*BLOCK]
            if mode=='dirty':tier[logical*BLOCK:(logical+count)*BLOCK]=b'X'*(count*BLOCK)
            cached.append((struct.pack('<Q',M+logical),struct.pack('<QII',physical,count,3 if mode=='dirty' else 2)))
    mt=anode(90,cached,True);le(mt,28,'I',21);le(mt,BLOCK-40+8,'I',8);put(main,90,mt)
    nx=block(main,0);le(nx,40,'Q',512);le(nx,64,'Q',0x102);le(nx,1352,'Q',90);nx[1280:1296]=bytes([0x81])+bytes(range(1,16));put(main,0,nx);put(main,1,nx)
    secondary=bytearray(nx);secondary[1280]^=128;put(tier,0,secondary)
    for name,m,t in [(f'fusion-{mode}',main,tier)]:save(name,m);(out/(name+'.img.tier2')).write_bytes(t)
    if mode=='dirty':
        for bad in ['uuid','role','checksum','middle-checksum','middle-flags','middle-cycle','middle-target','missing']:
            m=bytearray(main);t=bytearray(tier)
            if bad=='uuid':b=block(t,0);b[72]^=1;put(t,0,b)
            elif bad=='role':b=block(t,0);b[1280]^=128;put(t,0,b)
            elif bad=='checksum':t[200]^=1
            elif bad=='middle-checksum':m[90*BLOCK+200]^=1
            elif bad in ['middle-flags','middle-target']:
                b=block(m,90);vo=struct.unpack_from('<H',b,58)[0];at=BLOCK-40-vo
                if bad=='middle-flags':le(b,at+12,'I',4)
                else:le(b,at,'Q',M+100)
                put(m,90,b)
            elif bad=='middle-cycle':
                b=anode(90,[(cached[0][0],struct.pack('<Q',90))],True,level=1,children=2);le(b,28,'I',21);le(b,BLOCK-40+8,'I',8);put(m,90,b)
            name='fusion-'+bad+'-bad';save(name,m)
            if bad!='missing':(out/(name+'.img.tier2')).write_bytes(t)
# Fully covered sealed streams, external digest anchor deliberately separate.
for typ,alg in [(1,'sha256'),(2,'sha512_256'),(3,'sha384'),(4,'sha512')]:
    im=bytearray((out/f'apfs-sealed-{typ}.img').read_bytes());rs=records(block(im,7));hashes=[]
    for id,physical,count,offset in [(11,16,16,0),(11,32,2,16*BLOCK),(14,40,18,0),(17,60,1,0)]:
        digest=hashlib.new(alg,im[physical*BLOCK:(physical+count)*BLOCK]).digest();hashes.append((key(id,13)+struct.pack('<Q',(1<<56)|offset),struct.pack('<HB',count,len(digest))+digest))
    rs=sort(rs+hashes)
    def reseal(image,rows,anchor=True):
        root=bytearray(anode(200,sort(rows)));root[:32]=bytes(32);le(root,32,'H',27);le(root,BLOCK-40,'I',0x190);image[7*BLOCK:8*BLOCK]=root
        digest=hashlib.new(alg,root).digest();meta=block(image,90);meta[120:120+len(digest)]=digest;put(image,90,meta)
        v=block(image,4);v[240:256]=bytes(range(1,17));put(image,4,v)
        return bytes(range(1,17))+digest.ljust(64,b'\0')+struct.pack('<QII',0,typ,len(digest))
    anchor=reseal(im,rs);name=f'seal-covered-{typ}';save(name,im);(out/(name+'.anchor')).write_bytes(anchor)
    for bad in ['data','fext-remap','missing','overlap','replaced-root','anchor']:
        b=bytearray(im);pin=anchor
        if bad=='data':b[16*BLOCK+70122]^=1
        elif bad=='fext-remap':
            f=block(b,91);vo=struct.unpack_from('<H',f,58)[0];le(f,BLOCK-40-vo+8,'Q',60);put(b,91,f)
        elif bad=='missing':pin=reseal(b,[r for r in rs if r[0]!=hashes[0][0]])
        elif bad=='overlap':pin=reseal(b,rs+[(key(11,13)+struct.pack('<Q',(1<<56)|BLOCK),struct.pack('<HB',1,len(digest))+hashlib.new(alg,b[17*BLOCK:18*BLOCK]).digest())])
        elif bad=='replaced-root':
            changed=[(k,v if k!=key(12,3) else bytes(bytearray(v[:68])+struct.pack('<I',1)+v[72:])) for k,v in rs];reseal(b,changed)
        elif bad=='anchor':pin=bytes([anchor[0]^1])+anchor[1:]
        name=f'seal-covered-{typ}-{bad}-bad';save(name,b);(out/(name+'.anchor')).write_bytes(pin)
print('PASS authored Fusion stores and external-anchor sealed hash layouts')
# hdiutil standalone segment0/count0, with a real logical APFS payload and CRCs.
import base64,zlib
payload=bytes(make_apfs());sectors=len(payload)//512;crc=zlib.crc32(payload)
h=bytearray(204);struct.pack_into('>4sIQQQ',h,0,b'mish',1,0,sectors,0);struct.pack_into('>III',h,64,2,32,crc);struct.pack_into('>I',h,200,2)
table=bytes(h)+struct.pack('>IIQQQQ',1,0,0,sectors,0,len(payload))+struct.pack('>IIQQQQ',0xffffffff,0,sectors,0,0,0)
xml=b'<plist><dict><key>blkx</key><array><data>'+base64.b64encode(table)+b'</data></array></dict></plist>'
f=bytearray(512);struct.pack_into('>4sIIIQQQQQII',f,0,b'koly',4,512,1,0,0,len(payload),0,0,0,0);struct.pack_into('>III',f,80,2,32,crc);struct.pack_into('>QQ',f,216,len(payload),len(xml));struct.pack_into('>III',f,352,2,32,zlib.crc32(struct.pack('>I',crc)));struct.pack_into('>Q',f,492,sectors)
(out/'udif-standalone00.img').write_bytes(payload+xml+f)
for offset in [56,60]:
    bad=bytearray(f);struct.pack_into('>I',bad,offset,1);(out/('udif-mixed'+str(offset)+'-bad.img')).write_bytes(payload+xml+bad)
