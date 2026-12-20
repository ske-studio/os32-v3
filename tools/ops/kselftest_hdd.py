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
import traceback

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

BOOT_LOG = '/var/log/boot.log'
WEEKLY_MARKER = '/etc/kdebug-weekly'
DIAGNOSTIC_MODULES = ('kdebug.bin', 'hwdev.mod')


def candidate_sha(artifact):
    match = re.search(r'^commit:[ \t]+([a-f0-9]{40})(?: \(boot FD\))?$',
                      (artifact / 'BUILD_INFO.txt').read_text(), re.M)
    if not match:
        raise ValueError('missing media SHA in BUILD_INFO.txt')
    return match[1]


def check_media_ancestor(main_sha, media_sha):
    if main_sha != media_sha:
        sys.path.insert(0, str(TOOLS.parent))
        from tools.ci.media_ancestor import docs_parent

        while main_sha != media_sha:
            main_sha = docs_parent(TOOLS.parent, main_sha)


def stage_candidate(artifact, sha, mode, root, out, *, installed=False):
    if candidate_sha(artifact) != sha:
        raise ValueError('candidate SHA mismatch')
    subprocess.run(['sha256sum', '--quiet', '-c', 'SHA256SUMS'], cwd=artifact, check=True)
    sums = {name: digest for digest, name in
            (line.split() for line in (artifact / 'SHA256SUMS').read_text().splitlines())}
    packages = sorted(name for name in sums if name.startswith('packages/') and name.endswith('.PKG'))
    for required in ('kernel.map', 'vmkernel.lz4', 'packages/BOOT.PKG', 'packages/MINIMAL.PKG'):
        if required not in sums:
            raise ValueError(f'HDD diagnostics require distribution media: missing {required}')
    if installed:
        packages = [name for name in packages if re.fullmatch(r'packages/MINIMAL\d*\.PKG', name)]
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
    if (root / BOOT_LOG.lstrip('/')).exists() or (root / WEEKLY_MARKER.lstrip('/')).exists():
        raise ValueError('unexpected packaged boot evidence or weekly marker')
    (root / 'etc/system.cfg').write_text('{"KDEBUG":1,"GUI":0}\n')
    if mode == 'weekly':
        (root / WEEKLY_MARKER.lstrip('/')).touch()
    image = (root / 'boot/vmkernel.lz4').read_bytes()
    if hashlib.sha256(image).hexdigest() != sums['vmkernel.lz4']:
        raise ValueError('installed kernel differs from artifact')
    crc = f'{pair_crc(image):08x}'
    for name in ('kernel.map', 'BUILD_INFO.txt', 'SHA256SUMS'):
        shutil.copyfile(artifact / name, out / name)
    for name in (*DIAGNOSTIC_MODULES, 'vmkernel.lz4'):
        shutil.copyfile(root / 'boot' / name, out / name)
    bounds((out / 'kernel.map').read_text())
    return crc


def extract_partition(image, partition):
    sector_size = pc98pt.SECTOR_SIZE
    with image.open('rb') as source:
        geom = pc98pt.nhd_geometry(source.read(sector_size))
        source.seek(geom['header_size'] + sector_size * pc98pt.PT_LBA)
        entry = pc98pt.find_os32(source.read(sector_size), geom['heads'], geom['spt'], geom['total'])
    if entry is None:
        raise ValueError('no OS32 partition on HDD')
    _, start, length = entry
    offset = geom['header_size'] + sector_size * start
    size = sector_size * length
    if image.stat().st_size < offset + size:
        raise ValueError('truncated HDD partition')
    subprocess.run(['dd', f'if={image}', f'of={partition}', f'skip={offset}', f'count={size}',
                    'iflag=skip_bytes,count_bytes', 'bs=1M', 'status=none'], check=True)
    return offset


def debugfs(partition, command, *, write=False, cwd=None):
    args = ['debugfs', '-w'] if write else ['debugfs']
    return subprocess.run([*args, '-R', command, partition], cwd=cwd,
                          capture_output=True, check=True)


def diagnostic_cfg(data):
    cfg = json.loads(data)
    if not isinstance(cfg, dict):
        raise ValueError('invalid system.cfg')
    cfg.update(KDEBUG=1, GUI=0)
    return json.dumps(cfg, ensure_ascii=False, separators=(',', ':')).encode() + b'\n'


def prepare_installed(image, root, work):
    """Enable weekly diagnostics on a copy of the FD-installed HDD."""
    partition = work / 'installed.ext2'
    offset = extract_partition(image, partition)
    kernel = debugfs(partition, 'cat /boot/vmkernel.lz4').stdout
    if kernel != (root / 'boot/vmkernel.lz4').read_bytes():
        raise ValueError('FD-installed HDD kernel differs from artifact')
    cfg = debugfs(partition, 'cat /etc/system.cfg')
    data = b'{}' if b'File not found' in cfg.stderr else cfg.stdout
    (root / 'etc/system.cfg').write_bytes(diagnostic_cfg(data))
    debugfs(partition, f'rm {BOOT_LOG}', write=True)
    if debugfs(partition, f'stat {BOOT_LOG}').stdout:
        raise ValueError('could not clear the previous boot.log')
    for name in (*(f'boot/{module}' for module in DIAGNOSTIC_MODULES),
                 'etc/system.cfg', WEEKLY_MARKER.lstrip('/')):
        data = (root / name).read_bytes()
        debugfs(partition, f'rm /{name}', write=True)
        debugfs(partition, f'write {name} /{name}', write=True, cwd=root)
        if (b'Type: regular' not in debugfs(partition, f'stat /{name}').stdout or
                debugfs(partition, f'cat /{name}').stdout != data):
            raise ValueError(f'could not install /{name} on the weekly HDD')
    with partition.open('rb') as source, image.open('r+b') as target:
        target.seek(offset)
        shutil.copyfileobj(source, target)


def ctl_command(base, paths, exe, *args, **kwargs):
    env = dict(os.environ, NP21W_AIDEBUG_URL=base, NP21W_DIR=paths.wsl, WIN_NP21W_DIR=paths.win)
    return subprocess.run([sys.executable, str(TOOLS / 'np21w_ctl.py'), *args, '--exe', exe],
                          env=env, **kwargs)


def installed_slot(base):
    instance = json.loads(emu.get('/api/instance', base=base))
    exe = np21w_ctl.to_wsl_path(instance['exe'])
    ini = np21w_ctl.to_wsl_path(instance['ini'])
    if not exe or not ini or instance.get('media_fresh') is False:
        raise ValueError('NP21/W did not report a current Windows slot')
    ini = Path(ini)
    exe = Path(exe)
    paths = np21w_ctl.Paths(str(exe.parent))
    config = np21w_ctl.parse_ini(ini.read_bytes(), ['aidbport', 'hdd1file'])
    if int(config['AIDBPORT']) != np21w_ctl.aidebug_port(base):
        raise ValueError('running slot ini does not match the requested API port')
    medium = config['HDD1FILE']
    if not np21w_ctl.is_win_abs(medium):
        medium = paths.win_of(medium)
    for device in instance.get('ide') or []:
        if (device.get('slot') == 0 and
                np21w_ctl.win_norm(device.get('path')) != np21w_ctl.win_norm(medium)):
            raise ValueError('mounted HDD differs from the running slot ini')
    image = np21w_ctl.to_wsl_path(medium)
    if not image or Path(image).suffix.lower() != '.nhd' or not Path(image).is_file():
        raise ValueError('running slot has no accessible installed NHD')
    return ini, paths, exe.name, Path(image), int(instance['pid'])


def stop_slot(base, paths, exe, out, filename, pid=None):
    stop = ['stop']
    if pid is not None:
        try:
            instance = json.loads(emu.get('/api/instance', base=base))
            same_pid = int(instance['pid']) == pid
        except (emu.EmuError, ValueError, KeyError):
            same_pid = False
        if not same_pid:
            stop += ['--pid', str(pid)]
    with (out / filename).open('w') as log:
        result = ctl_command(base, paths, exe, *stop, stdout=log, stderr=subprocess.STDOUT)
        if result.returncode:
            if pid is None or any(p.pid == pid for p in np21w_ctl.WinOps().list_processes()):
                result.check_returncode()
            log.write(f'NP21/W pid={pid} has already exited\n')


def observe_boot(base, pid, out):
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


def collect_boot(start, pid, base, paths, exe, medium, partition, out):
    try:
        start.check_returncode()
        observe_boot(base, pid, out)
    finally:
        observation_error = sys.exc_info()[1]
        try:
            stop_slot(base, paths, exe, out, 'stop.txt', pid)
            extract_partition(medium, partition)
            log = debugfs(partition, f'cat {BOOT_LOG}')
            if not log.stdout:
                raise RuntimeError(f'boot.log unavailable: {log.stderr.decode(errors="replace").strip()}')
            (out / 'boot.log').write_bytes(log.stdout)
        except Exception as cleanup_error:
            if observation_error is None:
                raise
            observation_error.add_note(f'boot.log recovery failed: {cleanup_error}')


def cold_boot(ini, image, out, *, base=None, paths=None, exe=np21w_ctl.DEFAULT_EXE):
    paths = paths or np21w_ctl.paths_from_env()
    raw = ini.read_bytes()
    port = int(np21w_ctl.parse_ini(raw, ['aidbport'])['AIDBPORT'])
    base = base or f'http://127.0.0.1:{port}'
    with tempfile.TemporaryDirectory(dir=paths.wsl, prefix='kst-') as slot_dir:
        slot = Path(slot_dir)
        medium = slot / image.name
        shutil.copyfile(image, medium)
        win = paths.win_of(str(PureWindowsPath(slot.name, medium.name)))
        derived, _ = transform(raw, {'HDD1FILE': win, 'FDD1FILE': '', 'FDD2FILE': '',
                                     'E_RESUME': 'false'})
        trial = slot.parent / (slot.name + '.ini')
        try:
            with trial.open('xb') as f:
                f.write(derived)
            start = ctl_command(base, paths, exe, 'start', '--ini', trial.name, '--alive', '0',
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
            (out / 'start.txt').write_text(start.stdout)
            match = re.search(r'^started .*? pid=(\d+) ', start.stdout, re.M)
            if not match:
                start.check_returncode()
                raise RuntimeError('missing cold boot PID')
            collect_boot(start, int(match[1]), base, paths, exe, medium,
                         image.parent / 'post-boot.ext2', out)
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
    for key in ('artifact', 'out'):
        parser.add_argument('--' + key, type=Path, required=True)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument('--ini', type=Path, help='reserved slot ini for a standalone HDD boot')
    source.add_argument('--installed-api', help='NP21/W API URL for the running FD-installed HDD')
    parser.add_argument('--sha', help='expected media commit')
    parser.add_argument('--main-sha', help='weekly target main commit')
    parser.add_argument('--mode', choices=['normal', 'weekly'], required=True)
    args = parser.parse_args()
    if args.installed_api and args.mode != 'weekly':
        parser.error('--installed-api requires weekly mode')
    args.out.mkdir(parents=True)
    try:
        run(args)
    except Exception:
        (args.out / 'failure.txt').write_text(traceback.format_exc())
        raise


def run(args):
    sha = candidate_sha(args.artifact)
    main_sha = args.main_sha or args.sha or sha
    identity = dict(main_sha=main_sha, media_sha=sha)
    (args.out / 'source.json').write_text(json.dumps(identity, indent=2) + '\n')
    if args.sha and args.sha != sha:
        raise ValueError('candidate SHA mismatch')
    check_media_ancestor(main_sha, sha)
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        root = work / 'root'
        crc = stage_candidate(args.artifact, sha, args.mode, root, args.out,
                              installed=bool(args.installed_api))
        image = work / 'candidate.nhd'
        if args.installed_api:
            base = args.installed_api.rstrip('/')
            ini, paths, exe, installed, pid = installed_slot(base)
            (args.out / 'installed-hdd.txt').write_text(str(installed) + '\n')
            stop_slot(base, paths, exe, args.out, 'stop-installed.txt', pid)
            shutil.copyfile(installed, image)
            prepare_installed(image, root, work)
            cold_boot(ini, image, args.out, base=base, paths=paths, exe=exe)
        else:
            disk(root, root, image, work)
            cold_boot(args.ini, image, args.out)
    summary = verify_boot(args.out, sha, crc, args.mode)
    summary.update(identity)
    (args.out / 'result.json').write_text(json.dumps(summary, indent=2) + '\n')
    print(json.dumps(summary))


if __name__ == '__main__':
    main()
