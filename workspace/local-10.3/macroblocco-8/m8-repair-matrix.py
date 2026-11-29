"""Current 61-gate traceability: never upgrades subset receipts to full acceptance."""
from pathlib import Path
import json
base=Path('/home/user/workspace/local-10.3/macroblocco-8');e=base/'evidence-m8-cache-repair'
template=json.loads((base/'evidence-m8-hfs-journal-alias/test-matrix-hfs-current.json').read_text())
hostpath=e/'host58/results.json';host=json.loads(hostpath.read_text())['suites'] if hostpath.exists() else []
passed={r['suite'] for r in host if not r['exit']}
extra={'SAFE-01':['10.3-foundation','input-maintenance','linux-usbhid'],'SAFE-02':['namespace-wide','fs-gate'],'SAFE-03':[],'APPLE-01':['apple-volumes','image8-manager'],'APPLE-02':['apple-ro-features'],'APPLE-03':['apple-ro-features'],'APPLE-04':['apple-volumes','apple-ro-features'],'APPLE-05':['apple-ro-features','lzbitmap'],'APPLE-06':['hfs-journal','image8-raw-cache'],'APPLE-07':['hfs-alias'],'APPLE-08':['apple-volumes','apfs-advanced'],'APPLE-09':['apfs-fusion-seal','apfs-advanced'],'APPLE-10':['apfs-fusion-seal','image8-manager'],'APPLE-11':['apfs-advanced'],'APPLE-12':['apfs-advanced'],'NTFS-04':['ntfs-advanced'],'NTFS-06':['ntfs-advanced','ntfs-streams-independent'],'NTFS-08':['image8-manager'],'LIFE-01':['image-source-lifetime'],'LIFE-02':['image8-manager','image8-raw-cache'],'FINAL-01':list(passed)}
guest={'APPLE-06':['hfs-live','hfs-recovery'],'APPLE-07':['hfs-live','hfs-recovery'],'APPLE-09':['apfs-live-regenerated','apfs-recovery-regenerated','authentic-sealed-live','authentic-sealed-recovery'],'APPLE-10':['fusion-live','fusion-recovery'],'APPLE-11':['apfs-live-regenerated','apfs-recovery-regenerated'],'APPLE-12':['apfs-live-regenerated','apfs-recovery-regenerated'],'APPLE-13':['apple-fonts-live']}
limitations={'APPLE-06':'Authored journal fixtures; authentic advanced corpus still required.','APPLE-07':'Contained authored AliasRecord v2; authentic corpus and additional variants remain.','APPLE-09':'Authentic AppCryptex guest file-read interoperability is not full guest seal audit or trusted Image4 certificate-chain/policy validation.','APPLE-10':'Authored paired Fusion/middle-tree fixtures; authentic Fusion corpus and other variants remain.','APPLE-11':'Authored snapshot fixtures; not authentic snapshot interoperability.','APPLE-12':'Authored System/Data fixture; not authentic firmlink corpus.','FINAL-01':'Fresh experimental 10.2.6 scoped matrix, not final 10.3 acceptance.','FINAL-02':'No installed/internal Recovery/complete transports/sectors/UI/fault/performance matrix on this ISO.'}
cases=[]
for row in template['cases']:
 r={k:row[k] for k in ['id','group','requirement','gate','acceptance']}
 names=set(extra.get(r['id'],[]))|{name for name in passed if 'test-'+name+'.sh' in r['gate']}
 r['supporting_host_receipts']=['host58/'+n+'.log.gz' for n in sorted(names&passed)]
 r['supporting_guest_receipts']=[]
 for name in guest.get(r['id'],[]):
  p=e/('guest/'+name+'-result.json')
  if p.exists() and json.loads(p.read_text()).get('passed'):r['supporting_guest_receipts'].append(str(p.relative_to(e)))
 r['status']='PARTIAL_CURRENT_EVIDENCE_NOT_FULL_GATE_ACCEPTANCE' if r['supporting_host_receipts'] or r['supporting_guest_receipts'] else 'OPEN_NO_CURRENT_ACCEPTANCE'
 if r['id']=='SAFE-01' and '10.3-foundation' in passed:r['status']='PASS_CURRENT_HOST_SAFETY_GATE'
 if r['id']=='USB-04':r['status']='BLOCKED_PHYSICAL_HARDWARE_NOT_AVAILABLE'
 r['remaining']=limitations.get(r['id'],'All criteria in acceptance remain binding; subset host/guest receipts do not close unexercised modes or missing variants.')
 cases.append(r)
(e/'test-matrix-current.json').write_text(json.dumps(dict(status='CACHE_REPAIR_CURRENT_PARTIAL_NOT_M8_ACCEPTANCE',all_m8_green=False,iso_sha256=json.loads((e/'artifact.json').read_text())['tinymacOS-10.2.6-x86_64.iso'],cases=cases),indent=2,ensure_ascii=False)+'\n');print(len(cases),'gates, full M8 acceptance false')
