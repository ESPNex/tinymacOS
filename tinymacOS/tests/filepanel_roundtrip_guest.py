#!/usr/bin/env python3
"""Focused real chooser save/hash gate on an existing GUI-installed fixture.
Requires the separately declared 128 KiB UI stress document; no host writes.
Clear terminal output before each command so an old equal hash cannot pass.
"""
from pathlib import Path
import os,json,hashlib,struct,sys,time
from image8_manager_guest import QA
import pixels
ROOT=Path(__file__).resolve().parents[1]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 fixture_path=Path(sys.argv[1]);fixture=json.loads(fixture_path.read_text());iso=Path(os.environ['TMC_STAGE_ISO']);assert fixture['passed'] and fixture['iso_sha256']==digest(iso)
 work=Path(fixture['work']);ev=work/'evidence';ev.mkdir(exist_ok=True);result={'passed':False,'iso_sha256':digest(iso),'work':str(work),'host_mutated_target':False,'terminal_scrollback_cleared':True,'checks':[]}
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(TMC_STORAGE='nvme',TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet')
 chunk=bytearray(b'X'*8192);chunk[:19]=b'LARGE_TEXTEDIT_128K';expected=hashlib.sha256(chunk*16).hexdigest();result['expected_sha256']=expected
 class Installed(QA):initial='Fs2Install'
 def terminal(g):g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale')
 def cmd(g,line,expect=None):
  g.key('meta_l-k');g.cmd(line,expect,timeout=180);result['checks'].append(line);print('PASS',line,flush=True)
 try:
  with Installed('/not-attached',work,ev,'chooser-fresh-proof',disk='target',boot_disk=True) as g:
   g.unlock();terminal(g);cmd(g,'shasum -a 256 Documents/Pagination/large.txt',expected)
   cmd(g,'rm Documents/Pagination/m8-chooser-proof.txt');cmd(g,'open Documents/Pagination/large.txt');g.visible('LARGE_TEXTEDIT_128K')
   g.key('meta_l-shift-s');g.visible('Salva',faces=(2,));x,y=g.visible('Salva col nome:',faces=(0,));g.click(x+170,y+5);g.key('meta_l-a');g.type('m8-chooser-proof.txt');g.key('ret');g.visible('m8-chooser-proof.txt');g.visible('Salvato su disco');result['checks'].append('Actual chooser selected/replaced the complete filename and displayed the exact new document title')
   terminal(g);cmd(g,'shasum -a 256 Documents/Pagination/m8-chooser-proof.txt',expected);cmd(g,'off');g.p.wait(timeout=25)
  with Installed('/not-attached',work,ev,'chooser-proof-coldboot',disk='target',boot_disk=True) as g:
   g.unlock();terminal(g);cmd(g,'shasum -a 256 Documents/Pagination/m8-chooser-proof.txt',expected);cmd(g,'off');g.p.wait(timeout=25)
  result['passed']=True
 except Exception as error:result['failure']=repr(error);raise
 finally:(fixture_path.parent/'filepanel-roundtrip-result.json').write_text(json.dumps(result,indent=2)+'\n')
if __name__=='__main__':main()
