"""Change ONLY the coordinator at a verified VM boundary, never stop a guest.
Pause coordinator (not its process group), let its current adapter/VM finish,
collect actual Linux child exit status plus unchanged assertion receipt, retain
original signature, then resume reordered missing-only campaign. No VM rerun.
"""
from pathlib import Path
import os,sys,signal,select,json,hashlib,subprocess,gzip,time
B=Path(__file__).resolve().parent;E=B/'evidence-m8-image4-auth';S=Path('/var/tmp/tmc-close');D=S/'vm-residual';R=Path('/home/user/tinymacOS')
main=int(sys.argv[1]);supervisor=int(sys.argv[2]);paused=False
sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest()
def stat(pid):return (Path('/proc')/str(pid)/'stat').read_text().rsplit(') ',1)[1].split()
def wait(pid):
 try:fd=os.pidfd_open(pid)
 except ProcessLookupError:return
 select.select([fd],[],[]);os.close(fd)
def qemus():
 found=[]
 for p in Path('/proc').glob('[0-9]*/comm'):
  try:
   if p.read_text().startswith('qemu-system'):found.append(int(p.parent.name))
  except OSError:pass
 return found
try:
 assert 'm8-vm-residual-runner.py' in (Path('/proc')/str(main)/'cmdline').read_bytes().decode().replace('\0',' ')
 os.kill(main,signal.SIGSTOP);paused=True
 # Signal delivery is asynchronous; yield once before observing the stop.
 # This is not a guest wait/poll and never signals the child or its group.
 time.sleep(.05);assert stat(main)[0]=='T'
 children=(Path('/proc')/str(main)/'task'/str(main)/'children').read_text().split();assert len(children)==1,children;child=int(children[0])
 cmd=(Path('/proc')/str(child)/'cmdline').read_bytes().decode().replace('\0',' ');assert 'm8-vm-residual-adapter.py' in cmd
 cfgpath=Path(cmd.strip().split()[-1]);cfg=json.loads(cfgpath.read_text());assert len(qemus())==1
 print('COORDINATOR_PAUSED_GUEST_UNTOUCHED_WAITING',cfg['name'],'adapter_pid',child,flush=True);wait(child)
 raw=stat(child);assert raw[0]=='Z';exit_status=int(raw[49]);exit_code=os.waitstatus_to_exitcode(exit_status)
 assert not qemus(),'Guest still active at boundary'
 receipt=Path(cfg['receipt']);j=json.loads(receipt.read_text());assert j['job']==cfg
 assert sha(R/'tests'/cfg['script'])==j['script_sha256'] and sha(B/'m8-vm-residual-adapter.py')==j['adapter_sha256']
 if exit_code==0:assert j['passed'] and j['assertions_preserved'] and j['boots']
 else:assert not j['passed']
 frozen=json.loads((S/'frozen-sources-index.json').read_text());assert all(sha(R/n)==h for n,h in frozen.items())
 signature=hashlib.sha256(json.dumps(dict(config=cfg,script_sha256=j['script_sha256'],adapter_sha256=j['adapter_sha256']),sort_keys=True).encode()).hexdigest();(D/(cfg['name']+'.signature')).write_text(signature)
 state=json.loads((E/'vm-residual/status.json').read_text());original=json.loads(json.dumps(state))
 rows=[v for v in state['jobs'] if v['stage']==cfg['name']];assert len(rows)==1 and rows[0]['status']=='RUNNING';rows[0].update(status='PASS' if exit_code==0 else 'FAIL',exit=exit_code)
 proof=dict(scope=__doc__,old_coordinator_pid=main,old_supervisor_pid=supervisor,adapter_pid=child,completed_case=cfg['name'],actual_linux_wait_status=exit_status,actual_child_exit_code=exit_code,receipt_sha256=sha(receipt),signature=signature,source_changes=[],vm_interrupted=False,vm_repeated=False,old_coordinator_final_state='INTERRUPTED_ONLY_AFTER_CURRENT_ADAPTER_EXIT')
 (E/'safe-coordinator-handoff.json').write_text(json.dumps(proof,indent=2)+'\n');(E/'safe-coordinator-handoff-original-status.json').write_text(json.dumps(original,indent=2)+'\n');state['coordinator_handoff']=proof
 os.kill(main,signal.SIGKILL);paused=False;wait(supervisor)
 (E/'vm-residual/status.json').write_text(json.dumps(state,indent=2)+'\n');(E/'vm-residual'/receipt.name).write_bytes(receipt.read_bytes());log=D/(cfg['name']+'.log');(E/'vm-residual'/(log.name+'.gz')).write_bytes(gzip.compress(log.read_bytes(),mtime=0))
 print('SAFE_VM_BOUNDARY',cfg['name'],'actual_exit',exit_code,'NO_VM_REPEATED',flush=True)
 if exit_code:raise SystemExit(exit_code)
 assert not qemus()
 c=json.loads((E/'continuation.json').read_text());c.update(stage='safe-handoff-resumed-prioritized-missing-only',active_pid=os.getpid(),remaining_stage_outcomes='Current adapter finished with actual Linux child exit0 before coordinator handoff; VM untouched. Signature retained, no PASS repeated. New coordinator prioritizes missing checkpoint VM and locked-session scenarios; same source/ISO.');(E/'continuation.json').write_text(json.dumps(c,indent=2)+'\n')
 code=subprocess.run(['python3','-u',str(B/'m8-vm-residual-runner.py')],cwd=R).returncode;raise SystemExit(code)
finally:
 if paused:
  try:os.kill(main,signal.SIGCONT)
  except ProcessLookupError:pass
