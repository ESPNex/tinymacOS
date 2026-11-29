#!/usr/bin/env python3
"""Genuine externally supplied macOS APFS corpus, independently read by 7-Zip.
Historical unsealed volumes: not authentic Fusion, SSV or Apple-signed images.
No files are extracted with their long APFS names onto a Linux filesystem.
"""
from pathlib import Path
import argparse,hashlib,json,subprocess,time,urllib.request
PIN='84d0dd2c2e3df9017ed895143e7d305d679aee27'
FILES={'UdbzApfs.dmg':('60629f947cdbf725275f8c57d87caceec8865ffb855a84306272f9dd53bb4bfb','41cd7d55ab5391bdc2237f6473c946cbdba21d17'), 'UdifApfs.dmg':('6394338d63d493c58186fdf953471f72c576d27b41ac65a78413c537e220b715','cd50b234c9c24e636d93d9f9fef05793f524ecfc')}
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('corpus',type=Path);p.add_argument('output',type=Path);p.add_argument('seven',type=Path);p.add_argument('binaries',nargs='+',type=Path);a=p.parse_args()
    for d in [a.corpus,a.output]:
        if d.resolve().is_relative_to(Path('/home/user')):p.error('Keep corpus and output external')
        d.mkdir(parents=True,exist_ok=True)
    report={'release_ready':False,'scope':'Original macOS newfs_apfs748.77.9, unsealed normal/hardlink/symlink/Unicode metadata; not authentic Fusion/SSV','repository':'https://github.com/jief666/hdimount_diskimage_test','commit':PIN,'seven_sha256':sha(a.seven),'images':[]}
    for name,(expected,blob) in FILES.items():
        image=a.corpus/name;url=f'https://raw.githubusercontent.com/jief666/hdimount_diskimage_test/{PIN}/{name}'
        if not image.is_file():urllib.request.urlretrieve(url,image)
        raw=image.read_bytes();assert hashlib.sha256(raw).hexdigest()==expected
        assert hashlib.sha1(b'blob '+str(len(raw)).encode()+b'\0'+raw).hexdigest()==blob
        listing=subprocess.check_output([str(a.seven),'l','-slt',str(image)],text=True);(a.output/(name+'.listing.txt')).write_text(listing)
        assert 'newfs_apfs (748.77.9)' in listing
        entries=[]
        for text in listing.split('\n\n'):
            record=dict(line.split(' = ',1) for line in text.splitlines() if ' = ' in line)
            if record.get('Alternate Stream')=='-' and record.get('Mode','').startswith(('-','l')):entries.append(record)
        assert len(entries)==34,(name,len(entries))
        cases=[]
        for n,entry in enumerate(entries):
            path=entry['Path'];reference_path=entry.get('Symbolic Link') or path
            expected_bytes=subprocess.check_output([str(a.seven),'x','-so','-spd','-sns-',str(image),reference_path])
            expected_size=int(next(e['Size'] for e in entries if e['Path']==reference_path));assert len(expected_bytes)==expected_size
            reference=a.output/(name+'.'+str(n)+'.reference');reference.write_bytes(expected_bytes)
            case={'path':path,'utf8_bytes':len(path.encode()),'size':len(expected_bytes),'sha256':hashlib.sha256(expected_bytes).hexdigest(),'runs':[]}
            for binary in a.binaries:
                start=time.monotonic();log=a.output/(name+'.'+str(n)+'.'+binary.name+'.log')
                with log.open('wb') as f:r=subprocess.run([str(binary),str(image),'/'+name[:-4]+'/'+path,str(reference)],stdout=f,stderr=subprocess.STDOUT,timeout=90)
                case['runs'].append(dict(binary=binary.name,exit=r.returncode,seconds=round(time.monotonic()-start,3)))
                if r.returncode:
                    print(log.read_text(),flush=True);raise AssertionError((name,path,binary,r.returncode))
            cases.append(case)
        assert sha(image)==expected
        report['images'].append(dict(name=name,url=url,sha256=expected,git_blob_sha1=blob,cases=cases,unchanged=True))
        (a.output/'results.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n');print('PASS',name,len(cases),'files/symlinks across',len(a.binaries),'native manager modes',flush=True)
    print('PASS authentic macOS unsealed APFS corpus; do not infer Fusion/SSV authenticity',flush=True)
if __name__=='__main__':main()
