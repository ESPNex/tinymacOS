#!/usr/bin/env python3
"""Live QEMU/Terminal proof of NTFS named-DATA-stream create and write.
Uses a disposable 64 MiB NTFS partition; independently extracts/checks streams
with ntfscat after shutdown. This is guest software evidence, not hardware QA.
Usage: ntfs_ads_write_guest.py ISO
"""
from pathlib import Path
import hashlib, json, os, shlex, struct, subprocess, sys, tempfile, time
from image8_manager_guest import QA
import pixels
ROOT = Path(__file__).resolve().parents[1]

def digest(path):
    with Path(path).open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()

def run(*args):
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)

def main():
    iso = Path(sys.argv[1]).resolve()
    os.environ['PATH'] = '/usr/sbin:' + os.environ.get('PATH', '')
    os.environ['TMC_FONT'] = os.environ.get('TMC_FONT', str(ROOT / 'assets/type.tfn'))
    font = Path(os.environ['TMC_FONT']).read_bytes()
    pixels.b = font
    pixels.nf, pixels.ng = struct.unpack_from('<II', font, 4)
    pixels.codes = {c:j for j,c in enumerate(struct.unpack_from(f'<{pixels.ng}I', font, 12))}
    pixels.start = 12 + pixels.ng * 4
    pixels.pix = pixels.start + pixels.nf * (pixels.ng * 8 + 4)
    pixels.word.cache_clear()
    os.environ.update(TMC_MEM='512', TMC_SMP='2', TMC_POINTER='tablet', TMC_STORAGE='nvme')

    work = Path(tempfile.mkdtemp(prefix='tmc-ntfs-ads-write-guest-', dir='/var/tmp'))
    evidence = work / 'evidence'; evidence.mkdir()
    ntfs = work / 'ntfs.img'; ntfs.touch(); os.truncate(ntfs, 64 << 20)
    run('mkntfs', '-F', '-Q', str(ntfs))
    base = work / 'base.expected'; base.write_bytes(b'UNNAMED_BASE_MUST_STAY_INTACT\n')
    old_ads = work / 'note.expected'; old_ads.write_bytes(b'RESIDENT_ADS_BEFORE_GUEST\n')
    run('ntfscp', str(ntfs), str(base), '/carrier.bin')
    run('ntfscp', '-N', 'note', str(ntfs), str(old_ads), '/carrier.bin')

    disk = work / 'external.raw'
    mbr = bytearray(512); mbr[510:512] = b'\x55\xaa'; mbr[450] = 7
    struct.pack_into('<II', mbr, 454, 2048, (64 << 20) // 512)
    with disk.open('wb') as out, ntfs.open('rb') as src:
        out.write(mbr); out.truncate(65 << 20); out.seek(1 << 20)
        while chunk := src.read(1 << 20): out.write(chunk)
    ntfs.unlink()
    mbr_before = digest_bytes(disk.read_bytes()[:512])
    before = digest(disk)
    launcher = work / 'launch.sh'
    launcher.write_text('#!/bin/bash\nexec bash ' + shlex.quote(str(ROOT / 'tools/run-qemu.sh')) +
        ' -drive ' + shlex.quote('if=none,id=adsbacking,format=raw,file=' + str(disk)) +
        ' -device nvme,drive=adsbacking,serial=NTFSADSW "$@"\n')
    launcher.chmod(0o755)
    result = {'passed':False, 'release_ready':False, 'iso':str(iso), 'iso_sha256':digest(iso),
              'work':str(work), 'disk_sha256_before':before, 'mbr_sha256_before':mbr_before,
              'checks':[], 'scope':'Actual live QEMU guest + Terminal/VFS writes to named NTFS $DATA ADS; independent host ntfscat readback; not physical-hardware certification'}
    (work / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print('WORK ' + str(work), flush=True)

    def command(g, line, expected):
        g.visible('Sessione locale', 180, faces=(0,))
        g.key('meta_l-k')
        start = time.monotonic()
        g.cmd(line, expected, timeout=180)
        item = {'command':line, 'expected':expected, 'seconds':round(time.monotonic()-start, 3)}
        result['checks'].append(item)
        (work / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
        print('PASS ' + line, flush=True)

    def submit(g, line):
        g.visible('Sessione locale', 180, faces=(0,))
        g.key('meta_l-k'); g.type(line); g.key('ret')
        result['checks'].append({'submitted':line})
        (work / 'result.json').write_text(json.dumps(result, indent=2) + '\n')

    try:
        with QA(iso, work, evidence, 'ntfs-ads-live', live=True, launcher=launcher) as g:
            g.enroll(name='ADSQA')
            g.key('meta_l-spc'); g.type('Terminale'); g.key('ret'); g.visible('Sessione locale')
            command(g, 'cat /Volumes/disk0s1/carrier.bin', 'UNNAMED_BASE_MUST_STAY_INTACT')
            command(g, 'cat /Volumes/disk0s1/carrier.bin:note', 'RESIDENT_ADS_BEFORE_GUEST')
            submit(g, 'echo REPLACED_EXISTING_ADS > /Volumes/disk0s1/carrier.bin:note')
            command(g, 'echo EXISTING_ADS_WRITE_STATUS_$?', 'EXISTING_ADS_WRITE_STATUS_0')
            command(g, 'cat /Volumes/disk0s1/carrier.bin:note', 'REPLACED_EXISTING_ADS')
            submit(g, 'echo GUEST_CREATED_ADS > /Volumes/disk0s1/carrier.bin:guest-write')
            command(g, 'echo NEW_ADS_WRITE_STATUS_$?', 'NEW_ADS_WRITE_STATUS_0')
            command(g, 'cat /Volumes/disk0s1/carrier.bin:guest-write', 'GUEST_CREATED_ADS')
            command(g, 'cat /Volumes/disk0s1/carrier.bin', 'UNNAMED_BASE_MUST_STAY_INTACT')
            submit(g, 'off')
            g.p.wait(timeout=20)

        # Extract only the NTFS partition from the disposable raw device. Verify
        # the untouched unnamed stream and both changed/created ADS with an
        # independent NTFS utility, not the guest's own pathname/read path.
        volume_after = work / 'ntfs-after.img'
        with disk.open('rb') as src, volume_after.open('wb') as out:
            src.seek(2048 * 512); out.write(src.read(64 << 20))
        for name, expected in [('carrier.bin', base), ('note', None), ('guest-write', None)]:
            actual = work / (name.replace('.', '_') + '.out')
            if name == 'carrier.bin': cmdline = ['ntfscat', str(volume_after), '/carrier.bin']
            else: cmdline = ['ntfscat', '-n', name, str(volume_after), '/carrier.bin']
            with actual.open('wb') as dst: subprocess.run(cmdline, check=True, stdout=dst)
            if expected is not None: assert actual.read_bytes() == expected.read_bytes(), name
            elif name == 'note': assert actual.read_bytes() == b'REPLACED_EXISTING_ADS\n', name
            else: assert actual.read_bytes() == b'GUEST_CREATED_ADS\n', name
            result['checks'].append({'independent_ntfscat':name, 'sha256':digest(actual), 'bytes':actual.stat().st_size})
        with disk.open('rb') as f: assert digest_bytes(f.read(512)) == mbr_before, 'partition table/MBR changed'
        run('ntfsresize', '-i', '-f', str(volume_after))
        result['disk_sha256_after'] = digest(disk)
        result['mbr_sha256_after'] = mbr_before
        result['passed'] = True
    except Exception as error:
        result['failure'] = repr(error)
        raise
    finally:
        (work / 'result.json').write_text(json.dumps(result, indent=2) + '\n')
    print(json.dumps(result, indent=2), flush=True)

def digest_bytes(data):
    return hashlib.sha256(data).hexdigest()

if __name__ == '__main__':
    main()
