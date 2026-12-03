"""Boot the candidate PC-98 packages once on a disposable pc98emu slot."""
import argparse
import hashlib
import json
import os
from pathlib import Path, PureWindowsPath
import re
import shutil
import subprocess
import sys
import tempfile
import time

TOOLS = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(TOOLS))
import mkpkg
import np21w_ctl
import pc98pt
from mkmod import pair_crc
from np21w_ini import transform
from np21w_mcp import np21w_client as emu
from np21w_mcp.symbols import SymbolTable
from pc98_in2_image import disk
from kselftest_slack import bounds, verify_slack


def stage_candidate(artifact, sha, mode, root, out):
    info = (artifact / 'BUILD_INFO.txt').read_text()
    if not re.fullmatch('[a-f0-9]{40}', sha) or not re.search(
            rf'^commit:\s+{sha}$', info, re.M):
        raise ValueError('candidate SHA mismatch')
    subprocess.run(['sha256sum', '--quiet', '-c', 'SHA256SUMS'], cwd=artifact, check=True)
    sums = {name: digest for digest, name in
            (line.split() for line in (artifact / 'SHA256SUMS').read_text().splitlines())}
    packages = sorted(name for name in sums if name.startswith('packages/') and name.endswith('.PKG'))
    for required in ('kernel.map', 'vmkernel.lz4', 'packages/BOOT.PKG', 'packages/MINIMAL.PKG'):
        if required not in sums:
            raise ValueError(f'unverified candidate file {required}')
    for name in packages:
        for guest, kind, data in mkpkg.read_pkg(artifact / name)[1]:
            path = root / guest.lstrip('/')
            if not path.resolve().is_relative_to(root):
                raise ValueError(f'invalid package destination {guest}')
            if kind == mkpkg.PKG_TYPE_FILE:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
            else:
                path.mkdir(parents=True, exist_ok=True)
    for directory in ('tmp', 'var/log', 'home/user'):
        (root / directory).mkdir(parents=True, exist_ok=True)
    if (root / 'var/log/boot.log').exists() or (root / 'etc/kdebug-weekly').exists():
        raise ValueError('unexpected packaged boot evidence or weekly marker')
    (root / 'etc/system.cfg').write_text('KDEBUG=1\nGUI=0\n')
    if mode == 'weekly':
        (root / 'etc/kdebug-weekly').touch()
    image = (root / 'boot/vmkernel.lz4').read_bytes()
    if hashlib.sha256(image).hexdigest() != sums['vmkernel.lz4']:
        raise ValueError('installed kernel differs from artifact')
    crc = f'{pair_crc(image):08x}'
    for name in ('kernel.map', 'BUILD_INFO.txt', 'SHA256SUMS'):
        shutil.copyfile(artifact / name, out / name)
    for name in ('kdebug.bin', 'vmkernel.lz4'):
        shutil.copyfile(root / 'boot' / name, out / name)
    bounds((out / 'kernel.map').read_text())
    return crc


def cold_boot(ini, image, out):
    paths = np21w_ctl.paths_from_env()
    raw = ini.read_bytes()
    port = int(np21w_ctl.parse_ini(raw, ['aidbport'])['AIDBPORT'])
    base = f'http://127.0.0.1:{port}'
    with tempfile.TemporaryDirectory(dir=paths.wsl, prefix='kst-') as slot_dir:
        slot = Path(slot_dir)
        medium = slot / image.name
        shutil.copyfile(image, medium)
        win = paths.win_of(str(PureWindowsPath(slot.name, medium.name)))
        derived, _ = transform(raw, {'HDD1FILE': win, 'FDD1FILE': '', 'FDD2FILE': '',
                                     'E_RESUME': 'false'})
        trial = slot.parent / (slot.name + '.ini')
        ctl = [sys.executable, str(TOOLS / 'np21w_ctl.py')]
        env = dict(os.environ, NP21W_AIDEBUG_URL=base)
        try:
            with trial.open('xb') as f:
                f.write(derived)
            start = subprocess.run([*ctl, 'start', '--ini', trial.name, '--alive', '0'],
                                   env=env, stdout=subprocess.PIPE, text=True)
            (out / 'start.txt').write_text(start.stdout)
            match = re.search(r'^started .*? pid=(\d+) ', start.stdout, re.M)
            if not match:
                raise RuntimeError('missing cold boot PID')
            pid = int(match[1])
            try:
                start.check_returncode()
                deadline = time.monotonic() + 240
                while time.monotonic() < deadline:
                    if int(json.loads(emu.get('/api/instance', base=base))['pid']) != pid:
                        raise RuntimeError('slot instance changed')
                    lines = json.loads(emu.get('/api/tvram', base=base))['lines']
                    if any('OS32:/$' in line or np21w_ctl.READY_TEXT in line for line in lines):
                        break
                    time.sleep(1)
                else:
                    raise RuntimeError('HDD shell did not start')
                symbols = SymbolTable(out / 'kernel.map')
                counters = {}
                for name in ('kselftest_pass', 'kselftest_fail', 'memmap_audit_skip'):
                    address = symbols.resolve(name)
                    if not address:
                        raise ValueError(f'missing counter {name}')
                    reply = emu.get(f'/api/mem?addr={address:#x}&len=4&space=phys', base=base)
                    data = bytes.fromhex(json.loads(reply)['hex'])
                    if len(data) != 4:
                        raise ValueError(f'short counter {name}')
                    counters[name] = int.from_bytes(data, 'little')
                (out / 'counters.json').write_text(json.dumps(counters, indent=2) + '\n')
            finally:
                try:
                    instance = json.loads(emu.get('/api/instance', base=base))
                    same_pid = int(instance['pid']) == pid
                except (emu.EmuError, ValueError, KeyError):
                    same_pid = False
                stop = ['stop'] if same_pid else ['stop', '--pid', str(pid)]
                subprocess.run([*ctl, *stop], env=env, check=True)
            with medium.open('rb') as source:
                geom = pc98pt.nhd_geometry(source.read(512))
                source.seek(geom['header_size'] + 512)
                _, start_lba, _ = pc98pt.find_os32(source.read(512), geom['heads'], geom['spt'])
                source.seek(geom['header_size'] + 512 * start_lba)
                partition = image.parent / 'post-boot.ext2'
                with partition.open('wb') as target:
                    shutil.copyfileobj(source, target)
            log = subprocess.check_output(['debugfs', '-R', 'cat /var/log/boot.log', partition])
            (out / 'boot.log').write_bytes(log)
        finally:
            trial.unlink(missing_ok=True)


def verify_boot(out, sha, crc, mode):
    log = (out / 'boot.log').read_text(errors='replace')
    header = re.match(r'# OS32 boot log  Build [^\n]+  Commit ([0-9a-f]{7,40})  Image CRC '
                      r'([a-fA-F0-9]{8}) ', log)
    if not header or not sha.startswith(header[1]) or header[2].lower() != crc:
        raise ValueError('candidate boot.log identity')
    for pattern in (rf'^\[boot\] Image CRC: {crc} \(\d+ bytes, src=hdd\)$',
                    rf'^\[kdebug\] running pair {crc}$', r'^\[services\] SERVICES_READY public=1\b'):
        if not re.search(pattern, log, re.M | re.I):
            raise ValueError(f'missing boot record {pattern}')
    counters = json.loads((out / 'counters.json').read_text())
    if counters['kselftest_pass'] <= 0 or counters['kselftest_fail'] or counters['memmap_audit_skip']:
        raise ValueError('failed final counters or skipped audit')
    first, end = verify_slack((out / 'kernel.map').read_text(), log, mode)
    return dict(sha=sha, image_crc=crc, mode=mode, first=first, end=end, **counters)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('artifact', 'ini', 'out'):
        parser.add_argument('--' + key, type=Path, required=True)
    parser.add_argument('--sha', required=True)
    parser.add_argument('--mode', choices=['normal', 'weekly'], required=True)
    args = parser.parse_args()
    args.out.mkdir(parents=True)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        root = work / 'root'
        crc = stage_candidate(args.artifact, args.sha, args.mode, root, args.out)
        image = work / 'candidate.nhd'
        disk(root, root, image, work)
        cold_boot(args.ini, image, args.out)
    summary = verify_boot(args.out, args.sha, crc, args.mode)
    (args.out / 'result.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
