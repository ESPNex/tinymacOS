#!/usr/bin/env python3
"""Generate version-pinned Apple name tables from Unicode data, outside downloads.
Usage: build-apple-unicode.py /external/path/to/unicode
Inputs are pinned in vendor/unicode/ORIGIN.json; no locale/host Unicode version.
"""
from pathlib import Path
import hashlib, json, sys
root=Path(__file__).resolve().parents[1]
source=Path(sys.argv[1]).resolve()
lock=json.loads((root/'vendor/unicode/ORIGIN.json').read_text())
for name,info in lock.items():
    if hashlib.sha256((source/name).read_bytes()).hexdigest()!=info['sha256']:
        raise SystemExit('Changed Unicode input: '+name)
def database(path):
    decomp={}; ccc={}; lower={}
    for line in path.read_text().splitlines():
        f=line.split(';'); c=int(f[0],16)
        if int(f[3]):ccc[c]=int(f[3])
        if f[5] and not f[5].startswith('<'):decomp[c]=tuple(int(x,16) for x in f[5].split())
        if f[13]:lower[c]=(int(f[13],16),)
    return decomp,ccc,lower
def make(version):
    decomp,ccc,lower=database(source/('UnicodeData-'+version+'.txt'))
    fold={}
    if version=='9':
        for line in (source/'CaseFolding-9.txt').read_text().splitlines():
            line=line.partition('#')[0].strip()
            if not line:continue
            fields=[x.strip() for x in line.split(';')]
            if fields[1] in ('C','F'):fold[int(fields[0],16)]=tuple(int(x,16) for x in fields[2].split())
    else:fold=lower
    def flat(c):
        if version=='3.2' and (0x2000<=c<=0x2fff or 0xf900<=c<=0xfaff or 0x2f800<=c<=0x2faff):return (c,)
        if c in decomp:return sum((flat(x) for x in decomp[c]),())
        return (c,)
    normal={c:flat(c) for c in decomp if flat(c)!=(c,)}
    folded={}
    for c in set(decomp)|set(fold):
        mapped=sum((sum((flat(y) for y in fold.get(x,(x,))),()) for x in flat(c)),())
        if mapped!=(c,):folded[c]=mapped
    return normal,folded,ccc
text=['/* Generated Unicode data. See vendor/unicode/ORIGIN.json and licenses/Unicode.txt. */',
      'typedef struct {u32 code,offset;u8 count;} UNMap;',
      'typedef struct {u32 code;u8 value;} UNClass;']
for label,version in [('hfs','3.2'),('apfs','9')]:
    normal,folded,ccc=make(version)
    for variant,table in [('normal',normal),('folded',folded)]:
        assert max(map(len,table.values()))<=4
        data=[];rows=[]
        for c,seq in sorted(table.items()):rows.append('{0x%x,%d,%d}'%(c,len(data),len(seq)));data.extend(seq)
        text+=['static const u32 '+label+'_'+variant+'_data[]={'+','.join('0x%x'%c for c in data)+'};',
               'static const UNMap '+label+'_'+variant+'[]={'+','.join(rows)+'};']
    text+=['static const UNClass '+label+'_classes[]={'+','.join('{0x%x,%d}'%(c,v) for c,v in sorted(ccc.items()))+'};']
(root/'storage/unicode_data.h').write_text('\n'.join(text)+'\n')
