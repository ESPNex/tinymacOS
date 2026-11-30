"""Bounded HTTP Range extraction of hash-pinned genuine Apple corpus, no full IPSW.
Refuse servers ignoring Range. Payloads stay outside persisted workspace.
"""
from pathlib import Path
import urllib.request,io,zipfile,hashlib,json
URL='https://updates.cdn-apple.com/2023SummerFCS/fullrestores/032-69606/D3E05CDF-E105-434C-A4A1-4E3DC7668DD0/UniversalMac_13.5_22G74_Restore.ipsw'
import sys
OUT=Path(sys.argv[1]).resolve();assert not OUT.is_relative_to('/home/user');OUT.mkdir(parents=True,exist_ok=True)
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
files=[('096-63034-082.dmg','096-63034-082.dmg','d51423bf6b2614a21c99e6e4823d27487015eebf14c421362d96941801d1e6fe'),('Firmware/096-63034-082.dmg.root_hash','096-63034-082.dmg.root_hash','80e215527ee7086cc773fcc5a58fa5fb1018c83bc0ece3079e00905b198de343'),('Firmware/Manifests/restore/cryptex1/macOS Customer/apticket.j180dap.im4m','ticket.im4m','5d664050cd6b5d4e2452f5ca73f8dee44e299e5386ce839b7f5d5973bc75d778'),('kernelcache.release.vma2','kernelcache.release.vma2','631c3f18be1c50dd296360ce6fd57fd93810d579c4df3b35ff30f9596913febc')]
with zipfile.ZipFile(r) as z:
 for member,name,pin in files:
  assert z.getinfo(member).file_size<25_000_000;data=z.read(member);sha=hashlib.sha256(data).hexdigest();assert sha==pin;(OUT/name).write_bytes(data);rows.append(dict(member=member,file=name,size=len(data),sha256=sha));print('FETCHED',name,len(data),flush=True)
# Extract a static trust anchor from a separate official kernel binary, NEVER
# take an anchor from the ticket. The kernel also contains fake/test roots;
# only this precise DER fingerprint is provisioned in the product.
import lzfse
kernel=(OUT/'kernelcache.release.vma2').read_bytes();start=kernel.find(b'bvx2');assert start>=0;decoded=lzfse.decompress(kernel[start:]);root=decoded[1883304:1883304+1404]
assert decoded[2563928:2563928+1404]==root
assert hashlib.sha256(root).hexdigest()=='90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7'
(OUT/'apple-extra-content-root.der').write_bytes(root)
(OUT/'download-provenance.json').write_text(json.dumps(dict(url=URL,zip_length=r.length,fetched_bytes=r.fetched,requests=r.requests,files=rows,root_sha256=hashlib.sha256(root).hexdigest(),root_offsets=[1883304,2563928],trust_provisioning='Independent static anchor pinned from official Apple kernel via authenticated HTTPS; no ticket-selected root, no test/fake root',signer_verified_by_this_downloader=False),indent=2)+'\n')
