#!/usr/bin/env python3
"""Prepared sequential next-turn host+targeted-guest stage; NOT all M8 gates.
Does not inherit any historical PASS. Physical/UI/installed/transport acceptance
and missing functionality must still be closed against the comprehensive plan.
Requires prepared external toolchain env (tools/env.sh), TMC_FONT and fixtures.
"""
from pathlib import Path
import argparse,hashlib,json,os,subprocess,time
ROOT=Path(__file__).resolve().parents[1]
def digest(p):
    with p.open('rb') as f:return hashlib.file_digest(f,'sha256').hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__)
    for arg in ['iso','manager','hfs','apfs','output']:p.add_argument('--'+arg,type=Path,required=True)
    p.add_argument('--fusion',type=Path);p.add_argument('--iso-sha256',required=True);p.add_argument('--host-only',action='store_true');a=p.parse_args()
    a.output=a.output.resolve()
    if a.output.is_relative_to(Path('/home/user')):p.error('Use disposable output outside workspace')
    a.output.mkdir(parents=True,exist_ok=True)
    if any(a.output.iterdir()):p.error('Fresh output required, never merge older PASS')
    assert digest(a.iso)==a.iso_sha256,'Artifact changed'
    assert (a.manager/'bulk/lzfse.dmg').is_file()
    if not a.host_only:
        assert (a.hfs/'journal-fixtures/journal-le-512-wrap.img').is_file()
        assert (a.apfs/'apfs-sealed-1-branch.img').is_file()
        assert Path(os.environ['TMC_FONT']).is_file()
    def sources():return {str(q.relative_to(ROOT)):digest(q) for q in sorted(ROOT.rglob('*')) if q.is_file() and q.suffix in ('.c','.h','.S','.inc','.py','.sh','.json') and '__pycache__' not in q.parts}
    before=sources();(a.output/'sources-before.json').write_text(json.dumps(before,indent=2)+'\n')
    result={'release_ready':False,'iso_sha256':a.iso_sha256,'scope':'Fresh57 HOST + APFS/HFS live and optical Recovery stage only; not full61gate/physical/M8 acceptance','rows':[]}
    def run(name,cmd,timeout):
        t=time.monotonic();code=125
        with (a.output/(name+'.log')).open('wb') as f:
            try:code=subprocess.run(cmd,cwd=ROOT,stdout=f,stderr=subprocess.STDOUT,timeout=timeout).returncode
            except subprocess.TimeoutExpired:code=124
        row=dict(test=name,exit=code,seconds=round(time.monotonic()-t,3));result['rows'].append(row)
        after=sources();result['source_changes']=[q for q in sorted(before.keys()|after.keys()) if before.get(q)!=after.get(q)]
        (a.output/'results.json').write_text(json.dumps(result,indent=2)+'\n');print(row,flush=True)
        assert digest(a.iso)==a.iso_sha256
        if result['source_changes']:raise SystemExit('Sources changed: reject run')
        if code:raise SystemExit(code)
    run('host57',['bash','tests/test-m8-implemented.sh',str(a.output/'host'),str(a.manager)],14400)
    if not a.host_only:
        for suite,fixtures in [('apfs',a.apfs),('hfs',a.hfs)]:
            for recovery in [False,True]:
                run(suite+('-optical-recovery' if recovery else '-live'),['python3','tests/'+suite+'_advanced_guest.py',str(a.iso),str(fixtures)]+(['--recovery'] if recovery else []),3600)
        if a.fusion:
            for recovery in [False,True]:
                run('fusion'+('-optical-recovery' if recovery else '-live'),['python3','tests/apfs_fusion_guest.py',str(a.iso),str(a.fusion)]+(['--recovery'] if recovery else []),3600)
    print('Automated stage finished; full acceptance is still explicitly NOT claimed',flush=True)
if __name__=='__main__':main()
