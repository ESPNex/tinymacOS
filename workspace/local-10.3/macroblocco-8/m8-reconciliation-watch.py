"""Event-driven acceptance reconciler: inotify, no polling and no guest.
Reconcile only fully completed current criteria after new serial VM PASS.
Stop after the continuation guard's final outcome. Never launch tests here.
"""
from pathlib import Path
import os,ctypes,struct,json,subprocess,select
B=Path(__file__).resolve().parent;E=B/'evidence-m8-image4-auth';P=E/'vm-residual';status=P/'status.json';guard=E/'serial-followup-state.json'
lib=ctypes.CDLL(None,use_errno=True);lib.inotify_init1.argtypes=[ctypes.c_int];lib.inotify_init1.restype=ctypes.c_int;lib.inotify_add_watch.argtypes=[ctypes.c_int,ctypes.c_char_p,ctypes.c_uint32];lib.inotify_add_watch.restype=ctypes.c_int
fd=lib.inotify_init1(os.O_CLOEXEC);assert fd>=0
for directory in [P,E]:assert lib.inotify_add_watch(fd,os.fsencode(directory),8)>=0
seen=set()
def reconcile():
 code=subprocess.run(['python3',str(B/'m8-reconcile-format-receipts.py')]).returncode
 if code:raise SystemExit(code)
def check():
 try:j=json.loads(status.read_text())
 except (OSError,ValueError):return
 completed={(v['stage'],v['status']) for v in j['jobs'] if v['status'] in ('PASS','REUSED_PASS')}
 new=completed-seen;seen.update(completed)
 if new:reconcile()
 try:g=json.loads(guard.read_text())
 except (OSError,ValueError):return
 if g['stage'].startswith(('SERIAL_CAMPAIGN_ENDED','STOPPED_UNKNOWN_FAILURE','STOPPED_NEW_FAILURE')):
  reconcile();print('RECONCILIATION_WATCH_ENDED',g['stage'],flush=True);raise SystemExit(0)
check();print('WATCHING_STAGE_COMPLETIONS_NO_POLLING_NO_VM',flush=True)
while True:
 select.select([fd],[],[])
 raw=os.read(fd,65536);at=0;relevant=False
 while at+16<=len(raw):
  wd,mask,cookie,n=struct.unpack_from('iIII',raw,at);at+=16;name=raw[at:at+n].split(b'\0',1)[0];at+=n
  if name in (b'status.json',b'serial-followup-state.json'):relevant=True
 if relevant:check()
