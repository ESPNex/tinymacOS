from pathlib import Path
import json,hashlib,subprocess,struct
b=Path('/var/tmp/tmc-m8-perf-apple');root=Path('/home/user/tinymacOS')
a=json.loads((b/'baseline-tcg.json').read_text());o=json.loads((b/'optimized-tcg.json').read_text());assert a['passed'] and o['passed']
for k in ['accelerator','cpu','smp','memory_mib','controller']:assert a[k]==o[k]
assert sorted(json.loads((b/'ab-source-differences.json').read_text()))==sorted(['include/tmcbfs2.h','storage/tmcbfs2.c','fs/tmcbfs2_runtime.c'])
# Compile/run only AFTER timed guests are stopped.
exe=b/'workload-check';subprocess.run(['gcc','-O2','-fno-builtin','-I'+str(root/'include'),str(root/'tests/pagination_workload_host.c'),str(root/'storage/tmcbfs2.c'),str(root/'crypto/sha256.c'),str(root/'kernel/string.c'),'-o',str(exe)],check=True)
proof=[]
for r in [a,o]:
 disk=Path(r['work'])/'target/system.raw'
 with disk.open('rb') as f:f.seek(1024+128+32);start,end=struct.unpack('<QQ',f.read(16))
 proof.append(json.loads(subprocess.check_output([str(exe),str(disk),str(start),str(end-start+1)],text=True)))
assert proof[0]==proof[1]
result=dict(status='PASS_CONTROLLED_PAGINATION_TCG_ONLY',baseline_iso=a['iso_sha256'],optimized_iso=o['iso_sha256'],production_source_differences=json.loads((b/'ab-source-differences.json').read_text()),configuration={k:a[k] for k in ['accelerator','cpu','smp','memory_mib','controller']},workload_identity=proof[0],sample_order='optimized then baseline; sequential, non-randomized, no simultaneous guest/compile; five warm samples per kind after first traversal',measurement=a['scope'],hardware_performance_claim=False,complete_m8=False,results={})
for kind in ['finder','picker']:
 av=[r for r in a['samples'] if r['kind']==kind];ov=[r for r in o['samples'] if r['kind']==kind];assert len(av)==len(ov)==5
 before=a['summary'][kind];after=o['summary'][kind];assert after['median']<before['median'];result['results'][kind]=dict(baseline=before,optimized=after,median_speedup=round(before['median']/after['median'],2),baseline_first_traversal_seconds=round(sum(x['seconds'] for x in a['traversal'] if x['kind']==kind),4),optimized_first_traversal_seconds=round(sum(x['seconds'] for x in o['traversal'] if x['kind']==kind),4))
(b/'tcg-comparison.json').write_text(json.dumps(result,indent=2)+'\n');print(json.dumps(result,indent=2))
