from pathlib import Path
import json,hashlib,subprocess,gzip,shutil,re,tarfile
b=Path('/var/tmp/tmc-m8-next');root=Path('/home/user');repo=root/'tinymacOS';docs=root/'workspace/local-10.3/macroblocco-8';out=docs/'evidence-m8-ntfs-namespace';out.mkdir(exist_ok=True)
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
for n,h in json.loads((b/'ntfs-current-source-hashes.json').read_text()).items():assert sha(repo/n)==h
rows=json.loads((b/'regressions.json').read_text());assert len(rows)==5 and all(r['exit']==0 for r in rows)
assert sum(s.startswith('CASE ') for s in (b/'manager.log').read_text().splitlines())==100
for p in b.iterdir():
 if p.is_file() and p.suffix in ('.log','.json','.diff','.py'):
  if p.suffix=='.log':(out/(p.name+'.gz')).write_bytes(gzip.compress(p.read_bytes(),mtime=0))
  else:shutil.copyfile(p,out/p.name)
guest=[]
for mode in ['live','recovery']:
 w=Path(re.search(r'^WORK (.+)$',(b/('ntfs-ads-'+mode+'.log')).read_text(),re.M)[1]);r=json.loads((w/'result.json').read_text());assert r['passed'] and r['backing_sha256_before']==r['backing_sha256_after'] and len(r['checks'])==15;assert r['iso_sha256']==sha(b/'build/tinymacOS-10.2.6-x86_64.iso');shutil.copyfile(w/'result.json',out/('ntfs-ads-'+mode+'-result.json'));guest.append(r)
compaction=json.loads((b/'checkpoint-compaction.json').read_text());assert sha(root/'private-backup/git-history/m8-checkpoint-incremental.bundle')==compaction['sha256'];assert not (root/'private-backup/git-history/m8-checkpoint.bundle').exists()
git=['git','--git-dir=/var/tmp/tmc-m8-authorized-git'];(out/'since-checkpoint.patch').write_bytes(subprocess.check_output(git+['diff','503ce8e3','--','tinymacOS']))
names=set(subprocess.check_output(git+['diff','--name-only','503ce8e3','--','tinymacOS'],text=True).splitlines()+subprocess.check_output(git+['ls-files','--others','--exclude-standard','--','tinymacOS'],text=True).splitlines())
with tarfile.open(out/'modified-sources.tar.gz','w:gz') as a:
 for name in sorted(names):
  p=root/name
  if p.is_file():a.add(p,arcname=name.removeprefix('tinymacOS/'))
(out/'modified-source-hashes.json').write_text(json.dumps({n:sha(root/n) for n in sorted(names) if (root/n).is_file()},indent=2)+'\n')
# Keep the plan current but retain the original scoped test receipts.
old=docs/'evidence-m8-advanced';p=old/'test-matrix.json';m=json.loads(p.read_text())
for c in m['cases']:
 if c['requirement']=='Stream nominati $DATA (ADS)':c.update(status='PARTIAL_NAMESPACE_RO_HOST_AND_GUEST_PASS',current_evidence=['../evidence-m8-ntfs-namespace/ntfs-public-final.log.gz','../evidence-m8-ntfs-namespace/ntfs-ads-live-result.json','../evidence-m8-ntfs-namespace/ntfs-ads-recovery-result.json'],remaining='RO selector stat/open/read plus ImageSource attach PASS live/optical Recovery. RW ADS deliberately refused; full installed/internal Recovery/Finder/fault/performance/residual attribute-list matrix still open.')
 if c['requirement']=='Regressione unica e build finale sigillata':c['current_note']='Previous 53/53 host applies to previous source. New NTFS namespace: targeted tests/100 manager cases/build + live/optical Recovery PASS; no automatic final-matrix carryover.'
p.write_text(json.dumps(m,indent=2,ensure_ascii=False)+'\n')
oldmanifest=json.loads((old/'manifest.json').read_text());oldmanifest['evidence']['test-matrix.json']={'bytes':p.stat().st_size,'sha256':sha(p)};oldmanifest['subsequent_update']='../evidence-m8-ntfs-namespace/manifest.json; previous artifact receipts are historical, checkpoint full bundle replaced by verified incremental backup, push still blocked';(old/'manifest.json').write_text(json.dumps(oldmanifest,indent=2,ensure_ascii=False)+'\n')
manifest=dict(status='M8_PARTIAL_NOT_RELEASE',pushed=False,push_error='HTTPS GitHub authentication unavailable',checkpoint='503ce8e3a7e5d5147119b20ea759803ff66016fd',checkpoint_compacted=compaction,advanced_edits_committed=False,manager_cases_pass=100,namespace_independent_host_modes=['normal','ASan+UBSan'],regressions=rows,iso_sha256=guest[0]['iso_sha256'],kernel_cache_sha256=sha(b/'build/KernelCache'),kernel_debug_sha256=sha(b/'build/kernel.debug'),build_exit=0,build_warnings=118,guest_modes=[r['mode'] for r in guest],commands_per_guest=15,source_hashes_match=True,backing_unchanged_both_guests=True,software_scope='RO NTFS selector stat/read public namespace and ImageSource attach current live/optical Recovery only. Previous 53-suite broad host regression is historical, not a full acceptance of current edits.',release_ready=False,video_uploaded=False,physical_hardware_tested=False)
manifest['evidence']={p.name:dict(bytes=p.stat().st_size,sha256=sha(p)) for p in sorted(out.iterdir()) if p.is_file() and p.name!='manifest.json'}
(out/'manifest.json').write_text(json.dumps(manifest,indent=2,ensure_ascii=False)+'\n')
print('Persisted',len(manifest['evidence']),'evidence files; workspace bytes',sum(p.stat().st_size for p in root.rglob('*') if p.is_file()))
