"""Only missing current-ISO bzip2/LZFSE/XZ n5; reuse ADC/zlib PASS, no repeat.
All original real-HID/attach/hash/warm/detach/backing assertions unchanged.
"""
from pathlib import Path
import hashlib,sys,json
p=Path(__file__).with_name('m8-codec-reference-harness.py');s=p.read_text();assert hashlib.sha256(s.encode()).hexdigest()=='1a37cb80a4b1fb7bf9f5670e924a6607c016f7c4d4ee3caaf40b45f6ce5b4f99'
a="codecs=['adc','zlib']";assert s.count(a)==1;s=s.replace(a,"codecs=['bzip','lzfse','xz']")
output=Path(sys.argv[3]);assert output.name!='codec-missing-three.json'
exec(compile(s,str(p),'exec'),{'__name__':'__main__','__file__':str(p),'__package__':None})
r=json.loads(output.read_text());assert r['passed'] and len(r['samples'])==15
r['supplement_scope']='Missing three codecs only; original current ADC/zlib n5 reused, not repeated. Same768MiB/TCG/SMP2/NVMe fixture setup, serialized without compilation/otherVM.'
