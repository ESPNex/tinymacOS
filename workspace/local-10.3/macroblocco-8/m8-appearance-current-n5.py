"""Five missing current-ISO appearance benchmark repetitions, serialized.
Uses original benchmark without changing input/UI/assertion/timing semantics.
No baseline or hardware/FPS speedup is inferred from these measurements.
"""
from pathlib import Path
import sys,runpy,json,hashlib,statistics
p=Path('/home/user/tinymacOS/tests/appearance8_benchmark.py');assert hashlib.sha256(p.read_bytes()).hexdigest()=='a540b0a7d5e95e2394ea621afccb825a8b4e4a0304ca16407a6d363b43d560f9'
iso=Path(sys.argv[1]);out=Path(sys.argv[2]);assert out.name!='appearance-current-n5.json'
r=dict(passed=False,iso_sha256=hashlib.sha256(iso.read_bytes()).hexdigest(),configuration=dict(accelerator='TCG',smp=2,memory_mib=768,controller='same default virtual controller as shipping appearance benchmark'),scope='Five independent fresh VM runs, same ISO/settings and six ordered appearance actions in each; host QMP/screenshot sampling overhead included; not GPU FPS or physical latency. Baseline comparison still separate.',repetitions=[],summary=[])
def save():out.write_text(json.dumps(r,indent=2)+'\n')
save()
for repeat in range(1,6):
 sample=out.with_name(out.stem+'-run'+str(repeat)+'.json');sys.argv=[str(p),str(iso),str(sample)]
 runpy.run_path(str(p),run_name='__main__');v=json.loads(sample.read_text());assert v['iso_sha256']==r['iso_sha256'] and len(v['measurements'])==6
 r['repetitions'].append(v);save();print('PASS appearance full repetition',repeat,flush=True)
for position in range(6):
 rows=[v['measurements'][position] for v in r['repetitions']];entry=dict(position=position,kind=rows[0]['kind'],target=rows[0]['target'],n=5,metrics={})
 assert all((x['kind'],x['target'])==(entry['kind'],entry['target']) for x in rows)
 for key in ['first_observed_change_seconds','last_observed_change_seconds','distinct_observed_frames']:
  values=[x[key] for x in rows];entry['metrics'][key]=dict(median=statistics.median(values),p95_nearest_rank=max(values),maximum=max(values))
 r['summary'].append(entry)
r.update(passed=True,p95_note='n5 empirical p95=max,not a stable tail estimate; repeated dark target actions kept separate by ordered position.');save()
