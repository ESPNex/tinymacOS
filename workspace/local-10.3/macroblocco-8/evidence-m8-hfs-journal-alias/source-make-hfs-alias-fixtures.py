#!/usr/bin/env python3
"""Author AliasRecord v2 and Resource Manager maps, without product imports.
Structural fixtures only, not a macOS-formatted/fsck-valid corpus.
"""
from pathlib import Path
import struct,subprocess,sys,json
p=Path(sys.argv[1]);p.mkdir(parents=True,exist_ok=True)
subprocess.run([sys.executable,str(Path(__file__).with_name('make-apple-volume-fixtures.py')),str(p/'base')],check=True)
base=bytearray((p/'base/hfsplus.img').read_bytes());DATE=3800000000
struct.pack_into('>I',base,1040,DATE)
leaf=base[12288:16384];count=struct.unpack_from('>H',leaf,10)[0];records=[]
for k in range(count):
 start=struct.unpack_from('>H',leaf,4096-2*(k+1))[0];end=struct.unpack_from('>H',leaf,4096-2*(k+2))[0];r=bytearray(leaf[start:end]);key=struct.unpack_from('>H',r)[0]+2;id=struct.unpack_from('>I',r,key+8)[0];struct.pack_into('>I',r,key+12,DATE+id);records.append(r)
def alias(target=11,kind=0,volume='Fixture',created=None,extra=b''):
 data=bytearray(150);struct.pack_into('>HHH',data,4,154+len(extra),2,kind);name=volume.encode('macroman');data[10]=len(name);data[11:11+len(name)]=name;struct.pack_into('>I2sHI',data,38,DATE,b'H+',0,2);data[50]=9;data[51:60]=b'old-name!';struct.pack_into('>II',data,114,target,DATE+target if created is None else created);struct.pack_into('>hh',data,130,-1,-1);return bytes(data)+extra+struct.pack('>hH',-1,0)
def resource(payload):
 data=struct.pack('>I',len(payload))+payload;head=struct.pack('>IIII',256,256+len(data),len(data),50);m=bytearray(50);m[:16]=head;struct.pack_into('>HH',m,24,28,50);struct.pack_into('>H4sHHhH',m,28,0,b'alis',0,10,0,65535);return head+bytes(240)+data+m
def node(records,previous=0,next=0):
 b=bytearray(4096);struct.pack_into('>II',b,0,next,previous);b[8]=255;b[9]=1;struct.pack_into('>H',b,10,len(records));at=14
 for k,r in enumerate(records):struct.pack_into('>H',b,4096-2*(k+1),at);b[at:at+len(r)]=r;at+=len(r)
 assert at<=4096-2*(len(records)+1);struct.pack_into('>H',b,4096-2*(len(records)+1),at);return b
def build(name,payload=None,mutation=None):
 image=bytearray(base);rs=list(records);block=600;locations={}
 targets=[('alias-file',30,alias()),('alias-folder',31,alias(13,1)),('alias-chain',32,alias(30)),('alias-cycle-a',33,alias(34)),('alias-cycle-b',34,alias(33)),('alias-dangling',35,alias(999)),('alias-symlink',36,alias(15))]
 unicode='Fixture'.encode('utf-16-be');targets.append(('alias-unicode',37,alias(volume='oldvolume',extra=struct.pack('>HHH',15,2+len(unicode),len(unicode)//2)+unicode)))
 for filename,id,data in targets:
  if id==30 and payload is not None:data=payload
  raw=bytearray(resource(data))
  if id==30 and mutation:mutation(raw)
  start=block;blocks=(len(raw)+511)//512;block+=blocks;image[start*512:start*512+len(raw)]=raw
  text=filename.encode('utf-16-be');key=struct.pack('>HIH',6+len(text),2,len(text)//2)+text;v=bytearray(248);struct.pack_into('>H',v,0,2);struct.pack_into('>II',v,8,id,DATE+id);struct.pack_into('>H',v,42,0o100644);struct.pack_into('>H',v,56,0x8000);struct.pack_into('>Q',v,168,len(raw));struct.pack_into('>III',v,180,blocks,start,blocks);rs.append(key+v);locations[filename]=dict(resource=start*512,alias_record=start*512+260)
  if name=='aliases':(p/(filename+'.alias')).write_bytes(data)
 # Rebuild linked leaves in a separately allocated catalogue extent.
 parts=[];chunk=[];used=14
 for r in rs:
  if used+len(r)+2*(len(chunk)+2)>4096:parts.append(chunk);chunk=[];used=14
  chunk.append(r);used+=len(r)
 if chunk:parts.append(chunk)
 cat=800*512;header=bytearray(base[8192:12288]);struct.pack_into('>I',header,14+10,1);struct.pack_into('>I',header,14+14,len(parts));struct.pack_into('>I',header,14+22,len(parts)+1)
 image[cat:cat+4096]=header
 for k,part in enumerate(parts,1):image[cat+4096*k:cat+4096*(k+1)]=node(part,k-1 if k>1 else 0,k+1 if k<len(parts) else 0)
 struct.pack_into('>Q',image,1024+272,(len(parts)+1)*4096);struct.pack_into('>III',image,1024+272+12,(len(parts)+1)*8,800,(len(parts)+1)*8)
 (p/(name+'.img')).write_bytes(image);return locations
locations=build('aliases')
def modify(offset,fmt,value):
 b=bytearray(alias());struct.pack_into('>'+fmt,b,offset,value);return bytes(b)
for name,payload in [('version',modify(6,'H',3)),('size',modify(4,'H',153)),('volume-date',modify(38,'I',DATE-1)),('volume-type',modify(42,'H',0x4858)),('network',modify(44,'H',1)),('target-date',modify(118,'I',1)),('target-kind',modify(8,'H',1)),('dangling',modify(114,'I',999)),('volume-name',alias(volume='Other')),('external-tag',alias(extra=struct.pack('>HH',9,0))),('tag-bounds',alias(extra=struct.pack('>HH',18,100)))]:build('bad-'+name,payload)
for name,mutation in [('map-header',lambda b:b.__setitem__(-50,99)),('resource-type',lambda b:b.__setitem__(len(b)-20,ord('x'))),('resource-offset',lambda b:b.__setitem__(len(b)-7,255)),('resource-length',lambda b:struct.pack_into('>I',b,256,65535)),('reference-offset',lambda b:struct.pack_into('>H',b,len(b)-14,65535))]:build('bad-'+name,mutation=mutation)
(p/'alias-fixtures.json').write_text(json.dumps(dict(scope='Authored HFS+ layouts, alis resource ID0 AliasRecord v2; not authentic macOS corpus',date=DATE,locations=locations),indent=2)+'\n');print('Generated HFS alias fixtures')
