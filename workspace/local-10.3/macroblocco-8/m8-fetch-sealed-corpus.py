"""Bounded HTTP Range extraction of hash-pinned genuine Apple corpus, no full IPSW.
Refuse servers ignoring Range. Payloads stay outside persisted workspace.
"""
from pathlib import Path
import urllib.request,io,zipfile,hashlib,json
URL='https://updates.cdn-apple.com/2023SummerFCS/fullrestores/032-69606/D3E05CDF-E105-434C-A4A1-4E3DC7668DD0/UniversalMac_13.5_22G74_Restore.ipsw'
OUT=Path('/var/tmp/tmc-overall/real-sealed');OUT.mkdir(exist_ok=True)
class Remote(io.RawIOBase):
 def __init__(self):
  self.pos=0;self.fetched=0;self.requests=[]
  with urllib.request.urlopen(urllib.request.Request(URL,headers={'Range':'bytes=0-0'}),timeout=45) as r:
   assert r.status==206 and r.headers['Content-Range'].startswith('bytes 0-0/');self.length=int(r.headers['Content-Range'].split('/')[-1]);assert len(r.read(2))==1
 def seekable(self):return True
 def readable(self):return True
 def tell(self):return self.pos
 def seek(self,offset,whence=0):
  self.pos=(0 if whence==0 else self.pos if whence==1 else self.length)+offset;assert 0<=self.pos<=self.length;return self.pos
 def read(self,size=-1):
  n=self.length-self.pos if size<0 else min(size,self.length-self.pos)
  if not n:return b''
  assert n<25_000_000 and self.fetched+n<70_000_000,(self.pos,n,self.fetched)
  at=self.pos
  with urllib.request.urlopen(urllib.request.Request(URL,headers={'Range':f'bytes={at}-{at+n-1}'}),timeout=90) as r:
   assert r.status==206 and r.headers['Content-Range']==f'bytes {at}-{at+n-1}/{self.length}',(r.status,dict(r.headers));data=r.read(n+1);assert len(data)==n
  self.pos+=n;self.fetched+=n;self.requests.append([at,n]);return data
r=Remote();rows=[]
with zipfile.ZipFile(r) as z:
 for name,target,expected in [('096-63034-082.dmg','mac-096-63034-082.dmg','d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe'),('Firmware/096-63034-082.dmg.root_hash','mac-096-63034-082.dmg.root_hash','80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343'),('BuildManifest.plist','mac-BuildManifest.plist','09e3d094f126bbc8d530aa230159b8d3077f3e193520a8e2b3b273e799d63834')]:
  info=z.getinfo(name);assert info.file_size<25_000_000;data=z.read(name);sha=hashlib.sha256(data).hexdigest();assert sha==expected,(name,sha);(OUT/target).write_bytes(data);rows.append(dict(member=name,file=target,size=len(data),sha256=sha));print('PASS',rows[-1],flush=True)
(OUT/'download-provenance.json').write_text(json.dumps(dict(url=URL,zip_length=r.length,fetched_bytes=r.fetched,requests=r.requests,files=rows,signer_verified=False),indent=2)+'\n')
