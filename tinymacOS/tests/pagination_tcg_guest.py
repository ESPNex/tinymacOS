#!/usr/bin/env python3
"""Installed TCG page latency, real native cursor/USB and bitmap completion.
Usage: pagination_tcg_guest.py FIXTURE_JSON ISO OUTPUT_JSON [--seed]
Seed is explicitly HOST/OFFLINE after real GUI installation, never installer proof.
No hardware/FPS/IRQ claims. Never run A/B concurrently or while compiling.
"""
from pathlib import Path
import sys,os,json,hashlib,struct,subprocess,time,math,statistics
from image8_manager_guest import QA
import pixels
ROOT=Path(__file__).resolve().parents[1]
def digest(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
 fixture=json.loads(Path(sys.argv[1]).read_text());iso=Path(sys.argv[2]).resolve();out=Path(sys.argv[3]).resolve();assert fixture['passed'] and fixture['iso_sha256']==digest(iso)
 w=Path(fixture['work']);disk=w/'target/system.raw';ev=w/'evidence';ev.mkdir(exist_ok=True)
 if '--seed' in sys.argv:
  with disk.open('rb') as f:f.seek(1024+128+32);a,b=struct.unpack('<QQ',f.read(16))
  exe=w/'pagination-stress';subprocess.run(['gcc','-O2','-fno-builtin','-I'+str(ROOT/'include'),str(ROOT/'tests/fs2_append_stress.c'),str(ROOT/'storage/tmcbfs2.c'),str(ROOT/'kernel/string.c'),'-o',str(exe)],check=True)
  subprocess.run([str(exe),str(disk),str(a),str(b-a+1),'Fs2Install'],check=True)
 font=Path(os.environ['TMC_FONT']).read_bytes();pixels.b=font;pixels.nf,pixels.ng=struct.unpack_from('<II',font,4);pixels.codes={c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I',font,12))};pixels.start=12+pixels.ng*4;pixels.pix=pixels.start+pixels.nf*(pixels.ng*8+4);pixels.word.cache_clear()
 os.environ.update(ACCEL='tcg',TMC_MEM='512',TMC_SMP='2',TMC_POINTER='tablet',TMC_STORAGE='nvme')
 class Installed(QA):initial='Fs2Install'
 r=dict(passed=False,release_ready=False,iso_sha256=digest(iso),kernel_sha256=fixture['kernel_sha256'],work=str(w),accelerator='tcg',cpu='max',smp=2,memory_mib=512,controller='nvme',host_seeded_stress='--seed' in sys.argv,scope='Host monotonic click-to-complete expected bitmap, includes QMP/screendump/pixel matcher; excludes typing; first traversal followed by five warm late-page samples; NOT bare-metal latency or FPS',samples=[],traversal=[])
 def save():out.parent.mkdir(parents=True,exist_ok=True);out.write_text(json.dumps(r,indent=2)+'\n')
 def strict(g,text,box=None):
  start=time.monotonic()
  while time.monotonic()-start<180:
   im=g.snap();im=im.crop(box) if box else im
   if pixels.locate(im,text,faces=(0,),threshold=.985):return
   if g.p.poll() is not None:raise AssertionError('guest exited')
   time.sleep(.08)
  raise AssertionError('Expected current complete frame: '+text)
 def check(g,kind,page,X,Y):
  if kind=='picker':strict(g,'Pagina '+str(page+1),(X+500,Y,X+760,Y+48))
  strict(g,'item-%04d'%(page*64),(X+171,Y+100,X+760,Y+360))
 def terminal(g):g.key('meta_l-spc');g.type('Terminale');g.key('ret');g.visible('Sessione locale',180)
 def command(g,line,expected=None):g.key('meta_l-k');g.cmd(line,expected,timeout=180)
 try:
  with Installed('/not-attached',w,ev,'pagination-benchmark',disk='target',boot_disk=True) as g:
   g.unlock();terminal(g);command(g,'open Documents/Pagination');tx,ty=g.visible('Pagination',180,faces=(3,));X,Y=tx-191,ty-29;strict(g,'item-0000')
   for kind in ['finder','picker']:
    if kind=='picker':
     terminal(g);command(g,'open -a TextEdit');g.visible('Testo semplice',180);g.key('meta_l-o');tx,ty=g.visible('Apri',180,faces=(2,));X,Y=tx-32,ty-23;g.key('meta_l-l');g.type('/Users/Fs2Install/Documents/Pagination');g.key('ret');strict(g,'item-0000')
    # Exactly the same actual window coordinates and workload in both builds.
    nx,ny,px=(X+752,Y+370,X+720) if kind=='finder' else (X+716,Y+32,X+682)
    for page in range(1,18):
     start=time.monotonic();g.click(nx,ny);check(g,kind,page,X,Y)
     r['traversal'].append(dict(kind=kind,page=page+1,seconds=round(time.monotonic()-start,4)));save()
    if kind=='finder':strict(g,'item-1099')
    for sample in range(5):
     g.click(px,ny);check(g,kind,16,X,Y)
     start=time.monotonic();g.click(nx,ny);check(g,kind,17,X,Y);seconds=time.monotonic()-start
     row=dict(kind=kind,sample=sample+1,page=18,seconds=round(seconds,4));r['samples'].append(row);print(row,flush=True);save()
    if kind=='picker':g.key('esc')
   chunk=bytearray(b'X'*8192);chunk[:19]=b'LARGE_TEXTEDIT_128K';expected=hashlib.sha256(chunk*16).hexdigest();terminal(g);command(g,'shasum -a 256 Documents/Pagination/large.txt',expected);command(g,'off');g.p.wait(timeout=25)
  r['summary']={kind:dict(n=5,median=statistics.median(v),p95_nearest_rank=sorted(v)[math.ceil(.95*len(v))-1],maximum=max(v),p95_note='n=5 => empirical p95 equals max, not a stable tail estimate') for kind in ['finder','picker'] if (v:=[x['seconds'] for x in r['samples'] if x['kind']==kind])};r['passed']=True
 except Exception as e:r['failure']=repr(e);raise
 finally:save()
if __name__=='__main__':main()
