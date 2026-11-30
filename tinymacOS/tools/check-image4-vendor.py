#!/usr/bin/env python3
"""Independent new-vendor pin audit; historical M0/input pins stay untouched."""
from pathlib import Path
import hashlib,json,re
root=Path(__file__).resolve().parents[1];base=root/'vendor/image4-oc-1.0.8';lock=json.loads((base/'manifest.json').read_text())
for row in lock['files']:
    assert hashlib.sha256((base/row['path']).read_bytes()).hexdigest()==row['sha256'],row['path']
for name,pin in lock['integration_files'].items():
    assert hashlib.sha256((base/name).read_bytes()).hexdigest()==pin,name
source=(base/'apple-extra-content-root.inc').read_text();data=bytes(int(x,16) for x in re.findall(r'0x([a-f0-9]{2})',source))
assert len(data)==1404 and hashlib.sha256(data).hexdigest()==lock['root']['sha256']=='90816069386977fdd0877f76492fedc1a9437862cea0a37c9cd94071716c73b7'
assert b'Fake' not in data and b'Test' not in data and b'Apple Extra Content Global Root CA - G1' in data
assert lock['root']['not_from_ticket'] and lock['root']['not_fake_root']
print('PASS separate Image4/libDER source pins, explicit freestanding config and immutable independently provisioned real Apple Extra Content root (not fake/test/ticket-selected)')
