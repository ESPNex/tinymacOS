from pathlib import Path
import json,hashlib,tarfile,gzip,shutil,difflib,os
root=Path('/home/user/tinymacOS');work=Path('/var/tmp/tmc-m8-final');before=work/'before';ev=Path('/home/user/workspace/local-10.3/macroblocco-8/evidence-m83b7-current');ev.mkdir(exist_ok=True)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def gzcopy(p,dest):
    with p.open('rb') as i,gzip.open(dest,'wb',compresslevel=9) as o:shutil.copyfileobj(i,o)
base=json.loads((work/'host-matrix/sources-before.json').read_text())
production={f:sha(root/f) for f in base if not f.startswith('tests/')};assert all(production[f]==base[f] for f in production)
(ev/'source-sha256.json').write_text(json.dumps(production,indent=2)+'\n')
changed=[];parents={};patch=[]
for p in sorted(before.rglob('*')):
    if not p.is_file():continue
    name=str(p.relative_to(before));q=root/name
    if q.is_file() and q.read_bytes()!=p.read_bytes():
        changed.append(name);parents[name]=sha(p)
        try:patch.extend(difflib.unified_diff(p.read_text().splitlines(True),q.read_text().splitlines(True),'a/'+name,'b/'+name))
        except UnicodeError:pass
extra=['compat/libzbitmap_decode.c','licenses/libzbitmap-MIT.txt','tests/lzbitmap_host.c','tests/test-lzbitmap.sh','tests/fixtures/lzbitmap-corpus.json','tests/test-m8-implemented.sh','tests/fixtures/localization6-m8-extensions.json','tests/localization6_source_contract.py','tests/large_disk_host.c','tests/fs2_import_host.c','docs/audit-10.3/ui-strings.csv','docs/audit-10.3/ui-strings-summary.json']
extra += [str(p.relative_to(root)) for p in (root/'vendor/libzbitmap').iterdir() if p.is_file()]
changed=sorted(set(changed+extra));(ev/'changed-source-sha256.json').write_text(json.dumps({n:sha(root/n) for n in changed},indent=2)+'\n');(ev/'parent-sha256.json').write_text(json.dumps(parents,indent=2)+'\n')
(ev/'production-and-tests.patch').write_text(''.join(patch))
with tarfile.open(ev/'before.tar.gz','w:gz',compresslevel=9) as t:
    for p in sorted(before.rglob('*')):
        if p.is_file():t.add(p,arcname=str(p.relative_to(before)),recursive=False)
with tarfile.open(ev/'changed-sources.tar.gz','w:gz',compresslevel=9) as t:
    for name in changed:t.add(root/name,arcname=name,recursive=False)
for p in work.glob('*.log'):gzcopy(p,ev/(p.name+'.gz'))
with tarfile.open(ev/'host-matrix.tar.gz','w:gz',compresslevel=9) as t:
    for p in sorted((work/'host-matrix').iterdir()):
        if p.is_file():t.add(p,arcname=p.name,recursive=False)
for p in work.glob('*.py'):shutil.copy2(p,ev/p.name)
for name in ['current-usb-results.json']:
    if (work/name).exists():shutil.copy2(work/name,ev/name)
# Capture authored fixtures and exact test scripts without large guest media.
with tarfile.open(ev/'authored-new-fixtures.tar.gz','w:gz',compresslevel=9) as t:
    for d in ('zbm13','zbm14'):
        for p in sorted((work/d).glob('*.img')):t.add(p,arcname=d+'/'+p.name,recursive=False)
    for p in sorted((work/'manager-fixtures').glob('*')):
        if p.is_file() and (p.name.startswith('set-') or p.name.startswith('ndif-') or p.name.startswith('legacy.')):t.add(p,arcname='containers/'+p.name,recursive=False)
# Persist independent result receipts and a few authentic screenshots.
for tag,logname in [('expanded-first','expanded-guest.log'),('expanded-final','expanded-guest-retry.log'),('adc-focused','adc-guest.log')]:
    line=(work/logname).read_text().splitlines()[0];assert line.startswith('WORK ');w=Path(line[5:]);shutil.copy2(w/'result.json',ev/(tag+'-result.json'))
    if (w/'registers.txt').exists():shutil.copy2(w/'registers.txt',ev/(tag+'-registers.txt'))
    if tag=='expanded-first':
        shutil.copy2(w/'evidence/failure-m81.png',ev/'expanded-first-timeout.png')
    if tag=='expanded-final':
        for image in ['03-apple-core-paths.png','06-segments-ndif.png','05-nested-lzfse-zlib.png']:
            p=w/'evidence'/image
            if p.exists():shutil.copy2(p,ev/image)
    log=w/'m81.log'
    if log.exists():gzcopy(log,ev/(tag+'-serial.log.gz'))
# USB matrix must be finished, all eight fresh receipts must identify this ISO.
usb=json.loads((work/'current-usb-results.json').read_text());assert len(usb['runs'])==8 and not any(r['exit'] for r in usb['runs'])
for row in usb['runs']:
    text=(work/row['log']).read_text();name=row['name'];workline=next((line[5:] for line in text.splitlines() if line.startswith('WORK ')),None)
    if workline:w=Path(workline)
    else:
        # Storage harness emits its JSON result directly at the end.
        pos=text.find('{\n');r=json.loads(text[pos:]);w=Path(r['work'])
    r=json.loads((w/'result.json').read_text());assert r.get('status')=='pass' or r.get('passed') is True;assert r['iso_sha256']==usb['iso_sha256']
    shutil.copy2(w/'result.json',ev/('usb-'+name+'-result.json'))
# Consolidate only actually completed tests, retaining all original failures.
original=json.loads((work/'host-matrix/results.json').read_text())['suites'];replacement={'10.3-foundation':'foundation-current.log','fs2-import':'fs2-import-current.log','image-source-lifetime':'lifetime-current.log'}
rows=[]
for row in original:
    if row['suite']=='legacy-input':continue
    if row['exit']:
        assert row['suite'] in replacement
        p=work/replacement[row['suite']];assert 'PASS' in p.read_text() and 'Assertion' not in p.read_text()
        rows.append({'suite':row['suite'],'result':'PASS_RETEST','initial_exit':row['exit'],'log':p.name+'.gz','sha256':sha(p)})
    else:rows.append({'suite':row['suite'],'result':'PASS','log':'host-matrix.tar.gz:'+row['log'],'sha256':row['sha256']})
p=work/'lzbitmap-corpus.log';assert p.read_text().count('PASS LZBITMAP 19 nonempty corpus pairs')==2
rows.append({'suite':'lzbitmap','result':'PASS','log':p.name+'.gz','sha256':sha(p)})
assert len(rows)==52
(ev/'host-consolidated.json').write_text(json.dumps({'status':'52 active suites passed with explicit retests; NOT a clean first run or complete final M8 gate','retired_unbuildable_test':{'suite':'legacy-input','initial_exit':1,'reason':'Harness requires deliberately retired USB facade sources; not reported PASS. Current canonical usbhid/usbcore/input and retirement gates executed. No physical PS2 claim.'},'product_sources_unchanged_during_tests':True,'test_only_changes':json.loads((work/'host-matrix/source-changes.json').read_text()),'suites':rows},indent=2)+'\n')
manifest={'schema':1,'status':'PARTIAL M8 checkpoint; requested advanced variants and full M8.4 acceptance remain open','iso_sha256':sha(work/'current-build/tinymacOS-10.2.6-x86_64.iso'),'kernel_debug_sha256':sha(work/'current-build/kernel.debug'),'build_exit':0,'build_warning_count':(work/'current-build.log').read_text().count('warning:'),'production_fingerprints_unchanged_during_regression':len(production),'host_active_suites_passed_after_retests':52,'fresh_usb_guest_passes':8,'fresh_integrated_guest_commands':108,'physical_hardware_tested':False,'source_parent_count':len(parents),'changed_and_new_source_count':len(changed),'limitations':['Not full advanced Apple/NDIF/NTFS or universal compatibility','HFS dirty journal/aliases, APFS sealed/Fusion/snapshots/firmlinks remain unimplemented','Further NTFS stream/list and container variants remain open','Initial 45s integrated guest timeout retained; 180s retry functional PASS, worst observed attach 162.235s; performance gate not closed','No complete current Recovery/installed/USB-filesystem/4Kn/graphics matrix','No release, bump, commit, push or upload performed']}
manifest['evidence']={str(p.relative_to(ev)):{'size':p.stat().st_size,'sha256':sha(p)} for p in sorted(ev.iterdir()) if p.is_file() and p.name!='manifest.json'}
(ev/'manifest.json').write_text(json.dumps(manifest,indent=2)+'\n');print(json.dumps({k:v for k,v in manifest.items() if k!='evidence'},indent=2))
