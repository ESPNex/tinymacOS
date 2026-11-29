import io,json,urllib.request,zipfile
from pathlib import Path
B=Path('/var/tmp/tmc-m8-fusion-seal');info=json.loads((B/'mac-selected.json').read_text())
class Remote(io.RawIOBase):
 def __init__(self):self.pos=0;self.size=info['filesize'];self.tail=(B/'mac-zip-tail').read_bytes()
 def seekable(self):return True
 def readable(self):return True
 def seek(self,off,whence=0):self.pos=off if whence==0 else self.pos+off if whence==1 else self.size+off;return self.pos
 def tell(self):return self.pos
 def read(self,n=-1):
  if n<0:n=self.size-self.pos
  n=min(n,self.size-self.pos);assert n<=256<<20
  if not n:return b''
  if self.pos>=self.size-len(self.tail):b=self.tail[self.pos-(self.size-len(self.tail)):self.pos-(self.size-len(self.tail))+n]
  else:
   req=urllib.request.Request(info['url'],headers={'Range':f'bytes={self.pos}-{self.pos+n-1}'})
   with urllib.request.urlopen(req,timeout=90) as r:
    assert r.status==206 and r.headers.get('Content-Range','').startswith(f'bytes {self.pos}-'),str(r.headers)
    b=r.read(n+1);assert len(b)==n
  self.pos+=len(b);return b
if __name__=='__main__':
 with zipfile.ZipFile(Remote()) as z:
  rows=[dict(name=i.filename,size=i.file_size,compressed=i.compress_size,offset=i.header_offset,crc=i.CRC) for i in z.infolist()]
  (B/'mac-zip-entries.json').write_text(json.dumps(rows,indent=2))
  for r in rows:
   if any(s in r['name'].lower() for s in ['.dmg','root_hash','buildmanifest']):print(r)
