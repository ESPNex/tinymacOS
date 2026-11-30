"""Independent 7-Zip resource-fork + upstream libzbitmap content oracle.
7-Zip direct logical extraction cannot decode this decmpfs type (exit2);
that failed direct extraction is NOT accepted. No project APFS/codec adapter.
"""
from pathlib import Path
import subprocess,ctypes,json,hashlib
root=Path('/home/user/tinymacOS');out=Path('/var/tmp/tmc-overall/real-sealed');lock=json.loads((root/'vendor/libzbitmap/ORIGIN.json').read_text())
def digest(p):return hashlib.sha256(p.read_bytes()).hexdigest()
for n,h in lock['source_files'].items():assert digest(root/'vendor/libzbitmap'/n)==h
reference=json.loads((out/'sealed-reference-cases.json').read_text())[0];path=reference['path']+':com.apple.ResourceFork';args=['/usr/bin/7z','x','-so','-sns',str(out/'mac-096-63034-082.dmg'),path];r=subprocess.run(args,capture_output=True,check=True);raw=r.stdout;assert len(raw)==721 and raw[8:12]==b'ZBM\x09';(out/'reference-resource.bin').write_bytes(raw)
subprocess.run(['gcc','-O2','-fPIC','-shared',str(root/'vendor/libzbitmap/libzbitmap.c'),'-o',str(out/'libzbitmap.so')],check=True)
lib=ctypes.CDLL(str(out/'libzbitmap.so'));lib.zbm_decompress.argtypes=[ctypes.c_void_p,ctypes.c_size_t,ctypes.c_void_p,ctypes.c_size_t,ctypes.POINTER(ctypes.c_size_t)];b=ctypes.create_string_buffer(65536);n=ctypes.c_size_t();assert lib.zbm_decompress(b,len(b),raw[8:],len(raw)-8,ctypes.byref(n))==0;sha=hashlib.sha256(b.raw[:n.value]).hexdigest();assert n.value==1118 and sha==reference['sha256']=='ec44095ab41ba012015df53ba0cc75bd494e151654069ff52989ec0580ce6ac2'
result=dict(passed=True,tool='7-Zip native APFS resource stream extraction + unmodified pinned upstream libzbitmap zbm_decompress, not project reader or compatibility decoder',args=args,seven_binary_sha256=digest(Path('/usr/lib/7zip/7z')) if Path('/usr/lib/7zip/7z').exists() else digest(Path('/usr/bin/7z')),libzbitmap_source_sha256=lock['source_files'],resource_bytes=len(raw),resource_sha256=hashlib.sha256(raw).hexdigest(),zbm_offset=8,output_bytes=n.value,sha256=sha,logical_7zip_extraction_note='Direct logical extraction refused this compression type, not treated as success; raw named resource stream extraction succeeds with exit0')
(out/'independent-file-reference.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
