"""Conservative per-criterion reconciliation of COMPLETE current VM receipts.
No tests are rerun. Pending/partial families never increment accepted count.
"""
from pathlib import Path
import json,hashlib,os
B=Path(__file__).resolve().parent;E=B/'evidence-m8-image4-auth';S=Path('/var/tmp/tmc-close');D=S/'vm-residual';R=Path('/home/user/tinymacOS')
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
frozen=json.loads((S/'frozen-sources-index.json').read_text());assert all((R/n).is_file() and sha(R/n)==h for n,h in frozen.items())
p=E/'test-matrix-current.json';m=json.loads(p.read_text());pin=m['iso_sha256'];hosts={v['suite'] for v in json.loads((S/'host-current-index/results.json').read_text())['suites'] if v['exit']==0}
def family(script):return [script+'-'+x for x in ['live','installed-adapted','recovery-adapted']]
def complete(names):
 for name in names:
  p=D/(name+'.json')
  if not p.is_file():return False
  j=json.loads(p.read_text())
  if not(j.get('passed') and j.get('assertions_preserved') and j['job']['iso_sha256']==pin and j['boots']):return False
  if sha(R/'tests'/j['job']['script'])!=j['script_sha256']:return False
  if j['adapter_sha256']!=sha(B/'m8-vm-residual-adapter.py'):return False
  if j['job']['mode'] in ('installed-adapted','recovery-adapted') and any(v['iso']!='/not-attached' or not v['boot_disk'] for v in j['boots']):return False
  values=[v['value'] for v in j['results'] if isinstance(v.get('value'),dict) and 'backing_sha256_before' in v['value']]
  if not values or any(v.get('passed') is not True or v.get('backing_sha256_after')!=v['backing_sha256_before'] for v in values):return False
 return True
rules=[
('APPLE-08',['apfs-checkpoint-'+x for x in ['live','installed-adapted','recovery-adapted']],['apple-volumes'],'All3 NEW complete VM checkpoint modes PASS: fragmented descriptor tree selects slot2;100 separately identified APSB objects/OMAP mappings exercise volume slot100 with actual file/hash;100 linear checkpoint descriptors with corrupted newest Fletcher header select coherent previous NX exposing slot2. Explicit checksum-correct NX type,OMAP type/node subtype,zeroXID,descriptor-cycle,encrypted and damaged-tree negatives refuse publication,full backing SHA invariant. Current authored host actual reader covers linear/tree NX/OMAP/XID/Fletcher and cleanup. No authentic-corpus claim or substitution by host-only tests.'),
('APPLE-06',family('hfs_advanced_guest'),['hfs-journal'],'Three complete fresh VM modes pass committed HFS journal RO overlay for little/big endian,512/4096 journal units,wrap and partial overlap; checksum/incomplete refusals and full backing SHA invariance. Current O1/O2 sanitizer host31cases compare every volume byte with independent replay oracle and sweep OOM/I/O cleanup. This accepts replay, not merely rejection of dirty volumes.'),
('APPLE-07',family('hfs_advanced_guest'),['hfs-alias'],'Three complete fresh VM modes resolve actual file/folder/chain/Unicode-volume/symlink aliases and exact70123B target hash; current O1/O2 host tests stale/external/cycle/resource-map/identity refusals,EOF/cross64KiB,OOM and all38I/O boundaries. Supported inventory: alis resourceID0,AliasRecordv2,CNID,file/folder kind,volume signature/name/creation date,target creation date,Unicode volume tag15,high-resolution dates16/17,contained ancestry/hardlink resolution. Unsupported v3/bookmarks/network/recursive image aliases are explicit. Optional mac_alias independent reference was NOT run; no authentic-alias corpus claim.'),
('APPLE-11',family('apfs_advanced_guest'),['apfs-advanced'],'Three fresh complete VM modes select the real APFS metadata snapshot and read SNAPSHOT_OLD_PROOF distinct from live APPLE_VOLUME_PROOF,with immutable full backing hash. Actual reader host tests snapshot root/XID metadata,list/stat/read/EOF,OOM/I/O and invalid roots. Not an FS2 checkpoint substitution.'),
('APPLE-12',family('apfs_advanced_guest'),['apfs-advanced'],'Three fresh complete VM modes hash actual streamed System/Data firmlink70123B target; current actual reader O1/O2 ASan/UBSan covers branched/cyclic fext,ambiguous/malformed/group mismatch and missing partner refusals,streamed lookup/EOF/OOM/I/O; all authored input SHA invariant. No authentic macOS firmlink corpus certification implied.'),
('CONTAINER-09',family('image8_macbinary_guest'),['image8-manager'],'Three complete fresh VM MacBinary envelopes run actual NDIF stored/ADC content reads,I/III and secondary header paths; corrupt reserved/bounds/map/modernCRC inputs rejected without devices; backing SHA invariant. Current manager host fixture matrix also covers classic MacBinaryII paths,CRC16/version/128B padding and rollback. MacBinaryI withoutCRC is explicitly reported checksum absent,never authenticated.'),
('CONTAINER-10',family('image8_appledouble_guest'),['image8-manager'],'Three fresh complete VM modes read paired AppleDoublev1/v2 stored+ADC ordinary data/resource files with source pin preventing unmount; malformed version/duplicate/data-entry/bounds/overlap/map/missing companion refused and no devices leaked,full backingSHA invariant. Current manager host adds AppleSinglev1/v2 both fork orders,pair identity/lifetime/OOM rollback. These are authored fixtures,not an authentic historic corpus.'),
('CONTAINER-04',['real-apple-'+x for x in ['live','installed','recovery']],['image8-checksums'],'Current original Apple SF-Mono/NY corpus passes full verify/attach/inner hash/detach/corruption-refusal flows in live/installed/nativeRecovery with whole backing invariance. Current O1/O2 checksum host tests encoded/logical/master CRC,IGNORE excluded,ZERO included,wrong inclusion refusal and unknown/absent unverified. CRC remains integrity detection,not authentication.')]
closed=[]
for ident,names,hs,review in rules:
 row=next(v for v in m['cases'] if v['id']==ident)
 if row['status'].startswith('ACCEPTED_SOFTWARE'):continue
 if not all(h in hosts for h in hs) or not complete(names):continue
 row.update(status='ACCEPTED_SOFTWARE_VM_CRITERION',criterion_review=review,supporting_guest_receipts=['vm-residual/'+n+'.json' for n in names],supporting_host_receipts=['host-current-index/'+n+'.log.gz' for n in hs],remaining='No unmet listed functional software criterion. Broader corpus,performance,transport matrix and physical gates remain separate.',receipt_pins={n:sha(D/(n+'.json')) for n in names});closed.append(ident)
# LIFE-03 needs the additional locked-session continuation cases, not just
# the six already-passed general FS contention scripts.
life_names=['fs-gate-'+str(s)+'-'+k for s in [1,2] for k in ['None','xhci','ehci']]+['session-lock-continuation-'+str(s) for s in [1,2]]
life=next(v for v in m['cases'] if v['id']=='LIFE-03');life_ok=all(h in hosts for h in ['fs-gate','native-storage-faults'])
for name in life_names:
 q=D/(name+'.json')
 if not q.is_file():life_ok=False;continue
 v=json.loads(q.read_text())
 if not(v.get('passed') and v.get('assertions_preserved') and v['job']['iso_sha256']==pin and v['boots']):life_ok=False;continue
 if sha(R/'tests'/v['job']['script'])!=v['script_sha256'] or sha(B/'m8-vm-residual-adapter.py')!=v['adapter_sha256']:life_ok=False;continue
 values=[x['value'] for x in v['results'] if isinstance(x.get('value'),dict) and x['value'].get('status')=='pass' and x['value'].get('source_disk_sha256_before_after')]
 if not values:life_ok=False;continue
 if name.startswith('session-lock-') and not any(any(c.get('name')=='Dying USB continuation drained while real session remained locked' for c in x.get('checks',[])) for x in values):life_ok=False
if life_ok and not life['status'].startswith('ACCEPTED_SOFTWARE'):
 life.update(status='ACCEPTED_SOFTWARE_VM_CRITERION',criterion_review='All6 complete UP/SMP x NVMe/xHCI/EHCI guest contention cases PASS: real input during held gate,two Terminal clients,deferred owner kill,129MiB full hash/detach/cleanup and source invariance. Additional targeted UP and SMP real locked-session tests PASS: Ctrl-C with pinned USB request,visible lock while owner remains held,dying kernel continuation fully drains BEFORE password unlock,then actual unlock/input and source invariance. Current host actual terminate/reap adds killed holder/waiter and sibling VM/stack reference retention,CPU migration/ticket wrap/IRQ/lock ordering,not a claim of immediate write cancellation.',supporting_guest_receipts=['vm-residual/'+n+'.json' for n in life_names],supporting_host_receipts=['host-current-index/'+n+'.log.gz' for n in ['fs-gate','native-storage-faults']],remaining='No unmet LIFE-03 software criterion; physical timing and unknown write outcomes remain separately scoped.');closed.append('LIFE-03')
m['accepted_software_gate_count']=sum(v['status'].startswith('ACCEPTED_SOFTWARE') for v in m['cases']);tmp=p.with_suffix('.tmp');tmp.write_text(json.dumps(m,indent=2)+'\n');os.replace(tmp,p)
if closed:
 report=B/'M8-IMAGE4-AUTENTICO-LATENZA.md'
 with report.open('a') as f:f.write('\n### Riconciliazione automatica conservativa\n\nNuovi gate con tutte le ricevute complete: '+', '.join(closed)+'. Totale aggiornato **'+str(m['accepted_software_gate_count'])+'/61**; criteri e hash delle prove nella matrice corrente. Nessun test ripetuto, nessun gate pendente contato come PASS.\n')
 cpath=E/'continuation.json';c=json.loads(cpath.read_text());c['accepted_software_gates']=m['accepted_software_gate_count'];c['latest_automated_closures']=closed;cpath.write_text(json.dumps(c,indent=2)+'\n')
result=dict(newly_accepted=closed,accepted=m['accepted_software_gate_count'],total=61,not_closed=61-m['accepted_software_gate_count'],all_61_accepted=False,source_changes=[])
# Keep the headline/progress receipt current as the serial VM advances.
import re
report=B/'M8-IMAGE4-AUTENTICO-LATENZA.md';text=report.read_text();updated=re.sub(r'\*\*\d+ gate software su 61\*\*','**'+str(result['accepted'])+' gate software su 61**',text,count=1)
if updated!=text:report.write_text(updated)
try:
 stages=json.loads((E/'vm-residual/status.json').read_text())['jobs'];running=[v['stage'] for v in stages if v['status']=='RUNNING'];active=running[-1] if running else None
except (OSError,ValueError):active=None
(E/'residual-progress-current.json').write_text(json.dumps(dict(accepted_software_gates=result['accepted'],total_gates=61,not_closed=result['not_closed'],source_changes=[],stage=active,all_61_accepted=False,physical_hardware_tested=False),indent=2)+'\n')
(E/'format-reconciliation-latest.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result),flush=True)
