"""External environment adapter: use bash for snapshot-normalized launcher mode.
No guest services, no target formatting, no skipped assertions. Shipping test
runs unchanged via runpy; only default executable invocation is made explicit.
"""
import os,runpy,sys
from pathlib import Path
root=Path('/home/user/tinymacOS');sys.path.insert(0,str(root/'tests'))
from guest import Guest
launcher=Path('/var/tmp/tmc-close/run-qemu-explicit-bash.sh')
launcher.write_text('#!/bin/bash\nexec bash /home/user/tinymacOS/tools/run-qemu.sh "$@"\n');launcher.chmod(0o755)
original=Guest.__init__
def explicit_bash(self,*args,**kwargs):
    if kwargs.get('launcher') is None:kwargs['launcher']=launcher
    original(self,*args,**kwargs)
Guest.__init__=explicit_bash
os.environ.update(TOOLROOT='/',OCR_ROOT='/')
runpy.run_path(str(root/'tests/fs2_install_guest.py'),run_name='__main__')
