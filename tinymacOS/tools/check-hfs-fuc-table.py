#!/usr/bin/env python3
"""Verify vendored FUC numerics against the pinned external reference.
Usage: check-hfs-fuc-table.py /external/path/to/linux-v6.12-hfsplus-tables.c
No network fetch, regeneration, baseline update or runtime locale dependency.
"""
from pathlib import Path
import hashlib,json,re,struct,sys
root=Path(__file__).resolve().parents[1]
origin=json.loads((root/'vendor/unicode/HFS-FUC-ORIGIN.json').read_text())
reference=Path(sys.argv[1]).read_bytes()
assert hashlib.sha256(reference).hexdigest()==origin['sha256'],'Pinned source changed'
def table(text,name):
    text=text.split(name+'[]',1)[1].split('};',1)[0].split('{',1)[1]
    text=re.sub(r'/\*.*?\*/|//[^\n]*','',text,flags=re.S)
    return [int(n,0) for n in re.findall(r'0[xX][0-9a-fA-F]+|\b[0-9]+\b',text)]
a=table(reference.decode(),origin['table']);b=table((root/origin['output']).read_text(),'hfs_fuc_table')
assert a==b and len(a)==2816
assert all(not n or n%256==0 and n+255<len(a) for n in a[:256])
folded=[a[a[c>>8]+(c&255)] if a[c>>8] else c for c in range(65536)]
assert folded[0]==65535 and folded[ord('A')]==ord('a') and folded[0x200c]==0
print(json.dumps({'status':'pass','reference_sha256':origin['sha256'],'entries':len(a),'bmp_inputs':len(folded),'mapping_sha256':hashlib.sha256(struct.pack('<65536H',*folded)).hexdigest(),'ignored_bmp_inputs':sum(c==0 for c in folded),'scope':'Numeric TN1150/FastUnicodeCompare table provenance; runtime normalization tested separately'},indent=2))
