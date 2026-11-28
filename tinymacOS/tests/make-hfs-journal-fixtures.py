#!/usr/bin/env python3
"""Authored HFS+ journal layouts, independent Python encoder/replay oracle.
Not a claim of authentic macOS/fsck corpus. No product parser imports.
Apple format references: JournalInfoBlock, JNLx header and block list layout.
"""
from pathlib import Path
import struct,subprocess,sys,json,hashlib
out=Path(sys.argv[1]);out.mkdir(parents=True,exist_ok=True)
subprocess.run([sys.executable,str(Path(__file__).with_name('make-apple-volume-fixtures.py')),str(out/'base')],check=True)
base=(out/'base/hfsplus.img').read_bytes()
def checksum(data):
 c=0
 for v in data:c=((c<<8)^(c+v))&0xffffffff
 return c^0xffffffff
JIB=1000*512;OFFSET=1048576;SIZE=65536
rows=[]
def build(name,endian='<',unit=512,wrap=False,continuation=False,empty=False,checks=True,partial=False):
 image=bytearray(base);struct.pack_into('>I',image,1028,1<<13);struct.pack_into('>I',image,1036,1000)
 struct.pack_into('>I',image,JIB,1);struct.pack_into('>QQ',image,JIB+36,OFFSET,SIZE)
 golden=bytearray(image);journal=bytearray(SIZE);start=SIZE-unit*2 if wrap else unit;pos=start;seq=10
 def put(data):
  nonlocal pos
  n=min(len(data),SIZE-pos);journal[pos:pos+n]=data[:n];journal[unit:unit+len(data)-n]=data[n:];pos=unit+(pos-unit+len(data))%(SIZE-unit)
 # Three overlapping committed updates plus a killed block. Underlying
 # catalogue is broken; first image is deliberately superseded, not invalid
 # journal data. The final overlay is the original valid volume catalogue.
 good=base[12288:16384];old=bytearray(good);old[-64:]=b'\xa5'*64
 updates=[] if empty else [[(12288,bytes(old))],[(12288+4096-unit,good[-unit:]) if partial else (12288,good),(None,bytes(unit))],[(0,bytes(golden[:4096]))]]
 if not empty:image[12288:16384]=bytes(4096)
 for index,items in enumerate(updates):
  header=bytearray(unit);flags=(1 if checks else 0)|(0 if continuation and index==1 else 2)
  if continuation and index==1:seq-=1
  count=1+len(items);used=unit+sum(len(data) for _,data in items)
  struct.pack_into(endian+'HHIII',header,0,(unit-16)//16,count,used,0,flags);struct.pack_into(endian+'I',header,28,seq)
  for k,(target,data) in enumerate(items,1):
   struct.pack_into(endian+'QII',header,16+16*k,(target//unit if target is not None else 2**64-1),len(data),checksum(data) if checks else 0)
   if target is not None:golden[target:target+len(data)]=data
  struct.pack_into(endian+'I',header,8,checksum(header[:32]));put(header)
  for _,data in items:put(data)
  seq+=1
 struct.pack_into(endian+'IIQQQIIII',journal,0,0x4a4e4c78,0x12345678,start,pos,SIZE,unit,0,unit,seq)
 struct.pack_into(endian+'I',journal,36,checksum(journal[:44]))
 image[OFFSET:OFFSET+SIZE]=journal;golden[OFFSET:OFFSET+SIZE]=journal
 # A separate replay decoder reconstructs all destination bytes from the
 # encoded journal, rather than relying solely on the generator's updates.
 oracle=bytearray(image);cursor=start
 while cursor!=pos:
  def read(at,n):
   first=min(n,SIZE-at);return journal[at:at+first]+journal[unit:unit+n-first]
  def advance(at,n):return unit+(at-unit+n)%(SIZE-unit)
  hdr=read(cursor,unit);count=struct.unpack_from(endian+'H',hdr,2)[0];used=struct.unpack_from(endian+'I',hdr,4)[0];at=advance(cursor,unit)
  for k in range(1,count):
   number,size,_=struct.unpack_from(endian+'QII',hdr,16+16*k)
   if number!=2**64-1:oracle[number*unit:number*unit+size]=read(at,size)
   at=advance(at,size)
  assert at==advance(cursor,used);cursor=at
 assert oracle==golden
 path=out/(name+'.img');path.write_bytes(image);(out/(name+'.golden')).write_bytes(golden)
 rows.append(dict(name=name,positive=True,unit=unit,endian=endian,wrap=wrap,sha256=hashlib.sha256(image).hexdigest(),oracle_sha256=hashlib.sha256(oracle).hexdigest()))
 return image,start,pos
for endian,label in [('<','le'),('>','be')]:
 for unit in [512,4096]:
  for wrap in [False,True]:build(f'journal-{label}-{unit}'+('-wrap' if wrap else ''),endian,unit,wrap)
build('journal-partial-overlap',partial=True);build('journal-continuation',continuation=True);build('journal-empty',empty=True);build('journal-no-block-checksums',checks=False)
image,start,end=build('journal-control')
def negative(name,mutate,header=False,blhdr=False):
 raw=bytearray(image);mutate(raw)
 if header:struct.pack_into('<I',raw,OFFSET+36,0);struct.pack_into('<I',raw,OFFSET+36,checksum(raw[OFFSET:OFFSET+44]))
 if blhdr:struct.pack_into('<I',raw,OFFSET+start+8,0);struct.pack_into('<I',raw,OFFSET+start+8,checksum(raw[OFFSET+start:OFFSET+start+32]))
 (out/('bad-'+name+'.img')).write_bytes(raw);rows.append(dict(name='bad-'+name,positive=False))
negative('journal-checksum',lambda b:b.__setitem__(OFFSET+36,b[OFFSET+36]^1))
negative('header-endian',lambda b:b.__setitem__(OFFSET+4,0))
negative('block-header-checksum',lambda b:b.__setitem__(OFFSET+start+8,b[OFFSET+start+8]^1))
negative('block-data-checksum',lambda b:b.__setitem__(OFFSET+start+512+100,b[OFFSET+start+512+100]^1))
negative('incomplete',lambda b:struct.pack_into('<Q',b,OFFSET+16,end-512),header=True)
negative('zero-progress',lambda b:struct.pack_into('<I',b,OFFSET+start+4,0),blhdr=True)
negative('entry-out-of-header',lambda b:struct.pack_into('<H',b,OFFSET+start+2,32),blhdr=True)
negative('target-oob',lambda b:struct.pack_into('<Q',b,OFFSET+start+32,len(b)//512),blhdr=True)
negative('self-target',lambda b:struct.pack_into('<Q',b,OFFSET+start+32,OFFSET//512),blhdr=True)
negative('info-target',lambda b:struct.pack_into('<Q',b,OFFSET+start+32,JIB//512),blhdr=True)
negative('bad-size',lambda b:struct.pack_into('<I',b,OFFSET+start+40,0),blhdr=True)
negative('missing-first',lambda b:struct.pack_into('<I',b,OFFSET+start+12,1),blhdr=True)
negative('unknown-flags',lambda b:struct.pack_into('<I',b,OFFSET+start+12,7),blhdr=True)
negative('external',lambda b:struct.pack_into('>I',b,JIB,2))
negative('need-init',lambda b:struct.pack_into('>I',b,JIB,5))
negative('no-journal-dirty',lambda b:struct.pack_into('>I',b,1028,0))
negative('inconsistent',lambda b:struct.pack_into('>I',b,1028,(1<<13)|(1<<11)))
# Valid second header checksum but wrong transaction sequence.
def sequence(b):
 at=OFFSET+start+512+4096;struct.pack_into('<I',b,at+28,77);struct.pack_into('<I',b,at+8,0);struct.pack_into('<I',b,at+8,checksum(b[at:at+32]))
negative('sequence',sequence)
(out/'journal-fixtures.json').write_text(json.dumps(dict(scope='Authored layouts + independent replay oracle, not authentic macOS corpus',cases=rows),indent=2)+'\n');print('Generated',len(rows),'journal cases')
