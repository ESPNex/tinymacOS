"""Wait, reconcile completed gates, and handle ONLY the pre-reviewed USB exit0
adapter defect without repeating the already completed successful USB script.
Unknown failures stop here. Never launch a second VM alongside the main runner.
"""
from pathlib import Path
import os,sys,json,hashlib,select,subprocess,gzip,shutil,time
B=Path(__file__).resolve().parent;E=B/'evidence-m8-image4-auth';S=Path('/var/tmp/tmc-close');D=S/'vm-residual';R=Path('/home/user/tinymacOS');state=E/'serial-followup-state.json'
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def note(stage,**kw):
 state.write_text(json.dumps(dict(stage=stage,pid=os.getpid(),all_61_accepted=False,**kw),indent=2)+'\n');print(stage,json.dumps(kw),flush=True)
def wait(pid):
 try:fd=os.pidfd_open(pid)
 except ProcessLookupError:return
 select.select([fd],[],[]);os.close(fd)
def reconcile():subprocess.run(['python3',str(B/'m8-reconcile-format-receipts.py')],check=True)
def no_qemu():
 found=[]
 for p in Path('/proc').glob('[0-9]*/comm'):
  try:
   if p.read_text().startswith('qemu-system'):found.append(str(p.parent))
  except OSError:pass
 assert not found,('Another VM still active',found)
def recover_known_exit0(job):
 receipt=D/job['receipt'];j=json.loads(receipt.read_text());cfg=j['job'];
 is_shipping=cfg['script']=='usb_filesystem_matrix_guest.py'
 is_recovery_wrapper=(Path(cfg['script']).name=='m8-usb-matrix-recovery-guest.py' and cfg.get('mode')=='recovery-adapted' and cfg.get('name','').startswith('usb-') and cfg.get('name','').endswith('-recovery'))
 assert is_shipping or is_recovery_wrapper
 assert j.get('failure')=='SystemExit(0)' and not j['passed'] and len(j['boots'])==2 and j['assertions_preserved']
 if is_shipping:
  assert sha(R/'tests'/cfg['script'])==j['script_sha256']
  assert sha(B/'m8-vm-residual-adapter.py')==j['adapter_sha256']=='a84d5529cfe6ec1d0baed97b991cd085d44278ba41e125e6abc704a696ef1b23'
 else:
  provenance=json.loads((E/'usb-recovery-wrapper-origin.json').read_text());wrapper=Path(cfg['script']);assert sha(wrapper)==j['script_sha256']==provenance['recovery_wrapper_sha256']
  assert sha(R/'tests/usb_filesystem_matrix_guest.py')==provenance['original_sha256']
  assert sha(B/'m8-vm-residual-adapter-external.py')==j['adapter_sha256']
  assert all(b.get('boot_disk') and b.get('iso')=='/not-attached' for b in j['boots'])
  assert cfg['gates']==['USB-02','NTFS-07']
 signature=hashlib.sha256(json.dumps(dict(config=cfg,script_sha256=j['script_sha256'],adapter_sha256=j['adapter_sha256']),sort_keys=True).encode()).hexdigest()
 assert (D/(cfg['name']+'.signature')).read_text()==signature
 values=[v['value'] for v in j['results'] if isinstance(v.get('value'),dict) and 'passed' in v['value']]
 assert values and all(v['passed'] is True for v in values)
 # This is the shipping script's final full-case assertion receipt, not an
 # inference from a printed PASS or a container signature.
 cases=[]
 for v in values:cases.extend(v.get('cases',[v]))
 assert cases
 for v in cases:
  assert v['passed'] is True and v['iso_sha256']==cfg['iso_sha256']
  assert v['outside_partition_sha256_before']==v['outside_partition_sha256_after']
  assert v.get('filesystem_check') and v.get('copy_sha256')
  assert sha(Path(v['work'])/'external.raw')==v['backing_sha256_after']
 if is_recovery_wrapper:
  controller,fs,sector=cfg['args'][2],cfg['args'][3],int(cfg['args'][4]);expected_case=f'{controller}-{fs}-{sector}'
  assert controller in ('xhci','ehci') and fs in ('fat32','ntfs','exfat','tmcfs2') and sector in (512,4096)
  assert len(cases)==1;v=cases[0];assert (v['controller'],v['case'],v['device_logical_bytes'])==(controller,expected_case,sector)
  assert v['mode']=='live then second cold live boot' and v['copy_sha256']=='42d26e0c8f1b6b1e620472622332c499a55cc3cbfc8d441dae76a7b5287725e9'
  assert {x['cold_boot'] for x in v['checks']}=={False,True} and v['backing_sha256_before']!=v['backing_sha256_after']
 attempt=cfg['name']+'-adapter-exit0-001';a=D/'attempts'/attempt;p=E/'vm-residual/attempts'/attempt;a.mkdir(parents=True,exist_ok=True);p.mkdir(parents=True,exist_ok=True)
 for f in [receipt,D/(cfg['name']+'.log'),D/(cfg['name']+'.job.json'),D/(cfg['name']+'.signature'),E/'vm-residual/status.json']:
  if f.is_file():
   shutil.copy2(f,a/f.name);(p/(f.name+('.gz' if f.suffix=='.log' else ''))).write_bytes(gzip.compress(f.read_bytes(),mtime=0) if f.suffix=='.log' else f.read_bytes())
 recovery_text=('All original shipping assertions completed, final result+independent filesystem check+payload hash+guards verified. Original adapter erroneously rejected SystemExit(0); original failed receipt retained, no VM rerun and no claim the wrapper itself passed.' if not is_recovery_wrapper else 'Both optical-Recovery-adapted guest boots, USB partition logical-block-size query, read/write/flush/remount/coldboot checks, exact payload hash, FAT32 fsck, outside-partition guards, and backing hash after writes verified from the preserved final result. Adapter misclassified the wrapper’s expected SystemExit(0); failed receipt retained and recovered from already completed guest results without rerun.')
 j.update(passed=True,status='USB_RECOVERY_SCRIPT_PASS_ORIGINAL_ADAPTER_EXIT0_DEFECT' if is_recovery_wrapper else 'SHIPPING_SCRIPT_PASS_ORIGINAL_ADAPTER_EXIT0_DEFECT',original_adapter_passed=False,shipping_script_exit_code=0,recovery=recovery_text,original_failed_attempt='vm-residual/attempts/'+attempt+'/')
 receipt.write_text(json.dumps(j,indent=2)+'\n');(E/'vm-residual'/receipt.name).write_bytes(receipt.read_bytes());note('RECOVERED_COMPLETE_USB_SCRIPT_WITHOUT_RERUN',case=cfg['name'],attempt=attempt,recovery_wrapper=is_recovery_wrapper)
wait_pid=int(sys.argv[1]);note('WAITING_EXISTING_SERIAL_CAMPAIGN',supervisor_pid=wait_pid);wait(wait_pid);no_qemu();reconcile()
status=json.loads((E/'vm-residual/status.json').read_text());failures=[j for j in status['jobs'] if j['status']=='FAIL']
if failures:
 last=failures[-1];receipt=D/last.get('receipt','missing')
 if receipt.is_file():
  data=json.loads(receipt.read_text())
  script_name=Path(data.get('job',{}).get('script','')).name
  if data.get('failure')=='SystemExit(0)' and (script_name=='usb_filesystem_matrix_guest.py' or script_name=='m8-usb-matrix-recovery-guest.py'): 
   recover_known_exit0(last);no_qemu();note('RESUMING_ONLY_MISSING_SIGNATURES_USB_EXIT_FIX')
   c=json.loads((E/'continuation.json').read_text());c.update(stage='guard-resumed-residual-runner',active_pid=os.getpid(),guard_state=str(state),remaining_stage_outcomes='Guard resumed only after exact known USB adapter exit0 defect was independently verified; completed shipping script reused, later missing USB cases use versioned exit0 adapter. Unknown failures remain stop conditions.');(E/'continuation.json').write_text(json.dumps(c,indent=2)+'\n')
   code=subprocess.run(['python3','-u',str(B/'m8-vm-residual-runner.py')],cwd=R).returncode
   while code:
    reconcile();fresh=json.loads((E/'vm-residual/status.json').read_text());failed=[x for x in fresh['jobs'] if x['status']=='FAIL']
    if not failed:note('STOPPED_NEW_FAILURE_REQUIRES_REVIEW',exit=code);raise SystemExit(code)
    candidate=failed[-1];path=D/candidate.get('receipt','missing');data=json.loads(path.read_text()) if path.is_file() else {}
    kind=Path(data.get('job',{}).get('script','')).name
    if data.get('failure')!='SystemExit(0)' or kind not in ('usb_filesystem_matrix_guest.py','m8-usb-matrix-recovery-guest.py'):
     note('STOPPED_UNKNOWN_FAILURE_REQUIRES_REVIEW',failed_stage=candidate);raise SystemExit(code)
    recover_known_exit0(candidate);no_qemu();note('RECOVERED_KNOWN_USB_EXIT0_AND_RESUMING_MISSING_ONLY',case=candidate['stage'])
    code=subprocess.run(['python3','-u',str(B/'m8-vm-residual-runner.py')],cwd=R).returncode
   reconcile();note('SERIAL_CAMPAIGN_ENDED_GATE_RECONCILIATION_COMPLETE');raise SystemExit(0)
 note('STOPPED_UNKNOWN_FAILURE_REQUIRES_REVIEW',failed_stage=last);raise SystemExit(1)
note('SERIAL_CAMPAIGN_ENDED_GATE_RECONCILIATION_COMPLETE')
