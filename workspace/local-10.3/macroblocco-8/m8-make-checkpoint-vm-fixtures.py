"""NEW authored APFS VM fixtures: 100 volume slots and 100 checkpoint headers.
Independent on-disk construction, no product parser imported or source changed.
No macOS-format/fsck/authentic-corpus certification is implied.
"""
from pathlib import Path
import ast,struct,json,hashlib,shutil,sys
R=Path('/home/user/tinymacOS');S=Path('/var/tmp/tmc-close');F=Path(__import__('os').environ.get('TMC_FRESH_ROOT','/var/tmp/tmc-matrix-fresh-20261118'))/'fixtures';D=Path(sys.argv[1]) if len(sys.argv)>1 else S/'fixtures/checkpoint-vm';D.mkdir(parents=True,exist_ok=True)
# Reuse only the existing test's pure format/checksum constructors. Do not
# execute its top-level fixture mutations or import any product reader.
p=R/'tests/make-apple-volume-fixtures.py';tree=ast.parse(p.read_text());names={'le','seal','obj','anode'};ns={'struct':struct,'BLOCK':4096};exec(compile(ast.Module(body=[n for n in tree.body if isinstance(n,ast.FunctionDef) and n.name in names],type_ignores=[]),str(p),'exec'),ns);le,seal,anode=ns['le'],ns['seal'],ns['anode'];BLOCK=4096
source=F/'apfs.img';base=source.read_bytes();assert len(base)==256*BLOCK;before=hashlib.sha256(base).hexdigest()
def put(image,at,b):image[at*BLOCK:(at+1)*BLOCK]=seal(bytearray(b))
def save(name,image):
 (D/name).write_bytes(image)
# All100 NX fs_oid slots point to separately identified APSB volume objects.
image=bytearray(base);nx=bytearray(base[:BLOCK]);le(nx,180,'I',100);nx[184:984]=bytes(800);records=[]
for j in range(100):
 oid=100+j;physical=100+j;le(nx,184+j*8,'Q',oid);v=bytearray(base[4*BLOCK:5*BLOCK]);le(v,8,'Q',oid);v[240:256]=(j+1).to_bytes(16,'little');v[704:960]=bytes(256);label=('Slot%03d'%(j+1)).encode();v[704:704+len(label)]=label;put(image,physical,v);records.append((struct.pack('<QQ',oid,1),struct.pack('<IIQ',0,BLOCK,physical)))
put(image,3,anode(3,records,fixed=True));put(image,0,nx);put(image,1,nx);save('apfs-100-volume-slots.img',image)
#100 descriptor slots; highest-XID candidate has bad Fletcher checksum. The
# previous valid checkpoint exposes slot2 (not present in the base NX), so
# reading /Volume2 proves actual fallback rather than using the initial NX.
image=bytearray(base);nx=bytearray(base[:BLOCK]);le(nx,104,'I',100);le(nx,112,'Q',100);put(image,0,nx)
for j in range(100):
 cp=bytearray(nx);le(cp,16,'Q',j+2);le(cp,180,'I',2);le(cp,184,'QQ',0,100);put(image,100+j,cp)
image[199*BLOCK]^=1;save('apfs-100-checkpoint-fallback.img',image)
# Individually checksum-correct type/subtype/XID negatives, not signature-only.
for name,block,offset,value in [('nx-type',0,24,13),('omap-type',2,24,13),('omap-subtype',3,28,14)]:
 image=bytearray(base);b=bytearray(image[block*BLOCK:(block+1)*BLOCK]);le(b,offset,'I',value);put(image,block,b);save('apfs-bad-'+name+'.img',image)
image=bytearray(base);b=bytearray(image[:BLOCK]);le(b,16,'Q',0);put(image,0,b);save('apfs-bad-nx-xid.img',image)
for name in ['apfs-checkpoint-tree.img','apfs-checkpoint-cycle.img','apfs-bad-checksum.img','apfs-encrypted.img']:shutil.copyfile(F/name,D/name)
assert hashlib.sha256(source.read_bytes()).hexdigest()==before
receipt=dict(prepared=True,guest_passed=False,authentic_corpus=False,source_sha256_unchanged=before,constructor_source_sha256=hashlib.sha256(p.read_bytes()).hexdigest(),expected_payload_sha256=hashlib.sha256(bytes((j*17+23)&255 for j in range(70123))).hexdigest(),cases={p.name:hashlib.sha256(p.read_bytes()).hexdigest() for p in D.glob('*.img')})
(D/'fixture.json').write_text(json.dumps(receipt,indent=2)+'\n');Path(__file__).with_name('evidence-m8-image4-auth').joinpath('checkpoint-vm-fixture-preparation.json').write_text(json.dumps(receipt,indent=2)+'\n');print('PREPARED',len(receipt['cases']),'new VM fixture cases; no guest PASS claimed')
