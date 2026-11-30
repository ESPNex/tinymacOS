"""Isolate catalogue's two-snapshot precondition without another GUI install.
Original backup/UI-stress fixture is byte-protected and never written here.
"""
from pathlib import Path
import json,hashlib,struct,subprocess,tempfile,os
R=Path('/home/user/tinymacOS');H=Path(__file__).resolve().parent;S=Path(os.environ.get('TMC_FRESH_ROOT','/var/tmp/tmc-matrix-fresh-20261118'));D=S/'vm-residual';output=D/'catalogue-clone.json';qa=D/'catalogue-qa';qa.mkdir(exist_ok=True)
if output.exists():
 previous=json.loads(output.read_text())
 if previous.get('passed') and Path(previous['clone_work']).exists():raise SystemExit(0)
def sha(p):
 with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
fixture=json.loads((S/'evidence/installed/fs2-install-guest-result.json').read_text());assert fixture['passed'];origin=Path(fixture['work']);source=origin/'target/system.raw';before=sha(source)
w=Path(tempfile.mkdtemp(prefix='tmc-fs2-install-catalogue-',dir='/var/tmp'));(w/'evidence').mkdir();subprocess.run(['cp','-a','--reflink=auto','--sparse=always',str(origin/'target'),str(w/'target')],check=True)
exe=D/'catalogue-clone-reset';subprocess.run(['gcc','-O2','-fno-builtin','-I'+str(R/'include'),str(H/'m8-catalogue-clone-reset.c'),str(R/'storage/tmcbfs2.c'),str(R/'kernel/string.c'),'-o',str(exe)],check=True)
with (w/'target/system.raw').open('rb') as f:f.seek(1024+128+32);a,b=struct.unpack('<QQ',f.read(16))
subprocess.run([str(exe),str(w/'target/system.raw'),str(a),str(b-a+1)],check=True);assert sha(source)==before
copy={**fixture,'work':str(w),'fixture_clone_of':str(origin),'host_restored_existing_snapshot':'installer-guest','host_formatted_target':False,'original_installation_not_repeated':True};(qa/'fs2-install-guest-result.json').write_text(json.dumps(copy,indent=2)+'\n')
output.write_text(json.dumps(dict(passed=True,scope=__doc__,iso_sha256=fixture['iso_sha256'],clone_work=str(w),source_work=str(origin),source_disk_sha256_before=before,source_disk_sha256_after=sha(source),clone_initial_snapshots=['Installazione','installer-guest'],original_gui_installation_not_repeated=True),indent=2)+'\n')
