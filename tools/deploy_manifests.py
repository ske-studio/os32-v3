#!/usr/bin/env python3
"""配備マニフェスト (層別 deploy.yaml) の一元定義とマージ

配備定義は所有する層ごとに分かれている。カーネル層が boot: と
ディレクトリ構造を持ち、ユーザーランドとゲームは自層の
files: だけを持つ。

このリストを二重に持つと必ず食い違う (実際 tools/deploy.yaml が層分割で
削除されたあと hostdrv_deploy.py だけが古い単一ファイルを見続け、
`make deploy` が無言の空振りになっていた)。参照側は必ずここを使うこと。
"""

import glob
import hashlib
import json
from pathlib import Path
import subprocess
import os
import sys

import yaml

PROJ_DIR = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 読み込み順 = マージ順。あとの層が boot: を持てば上書きする。
MANIFEST_RELPATHS = [
    os.path.join('build', 'core.yaml'),
    os.path.join('userland', 'deploy.yaml'),
    # 外部リポジトリ (git submodule)。未取得なら無いので load_merged が読み飛ばす。
    os.path.join('game', 'deploy.yaml'),
]

# 本体リポジトリが持つ層 (submodule を除く)。`make all` だけで成果物が揃うのは
# ここまでで、CD のパッケージ (tools/mkpkg.py --plan) はこの 2 つから作る。
CORE_MANIFEST_RELPATHS = MANIFEST_RELPATHS[:2]


READY = 'build/out/external.ready'


def external_inputs(root):
    sdk = root / 'build/sdk'
    digest = hashlib.sha256()
    for path in sorted(sdk.rglob('*')):
        if path.is_file() and '__pycache__' not in path.parts:
            digest.update(os.fsencode(path.relative_to(sdk)) + b'\0')
            digest.update(hashlib.sha256(path.read_bytes()).digest())
    inputs = {'sdk': digest.hexdigest()}
    git = ['git', '-C', str(root / 'game')]
    head = subprocess.check_output(git + ['rev-parse', 'HEAD']).decode().strip()
    dirty = bool(subprocess.check_output(git + ['status', '--porcelain']))
    inputs['game'] = [head, dirty]
    return inputs


def external_files(root):
    for rel in MANIFEST_RELPATHS[2:]:
        path = root / rel
        if path.is_file():
            for entry in yaml.safe_load(path.read_text())['filesystem']['files']:
                yield from resolve_entry(entry, root)


def deploy_paths(root, warn=False):
    root = Path(root)
    layers = CORE_MANIFEST_RELPATHS
    marker = root / READY
    if marker.is_file():
        try:
            valid = (all((root / rel).is_file() for rel in MANIFEST_RELPATHS[2:])
                     and json.loads(marker.read_text()) == external_inputs(root)
                     and all((root / host).is_file() for host, _ in external_files(root)))
        except (OSError, ValueError, subprocess.CalledProcessError):
            valid = False
        if valid:
            layers = MANIFEST_RELPATHS
        elif warn:
            print('外部の入力変更または成果物不足のため本体だけを配備します', file=sys.stderr)
    return [os.path.join(root, p) for p in layers]


def machine_dirs(machine, dirs=None, plan=None):
    if plan is None:
        with open(os.path.join(PROJ_DIR, 'build/packages.yaml'), encoding='utf-8') as f:
            plan = yaml.safe_load(f)
    return {**plan.get('machines', {}).get(machine, {}), **(dirs or {})}


def host_for(entry, machine, dirs):
    host = entry['host']
    if isinstance(host, dict):
        host = host[machine]
    return host.format_map(dirs)


def test_scripts(entries):
    """Build only nonempty suites, after machine selection."""
    if PROJ_DIR not in sys.path:
        sys.path.insert(0, PROJ_DIR)
    from tests.support.registry import ALWAYS, CLASS_PATHS

    suites = {}
    for entry in entries:
        if 'test' not in entry.get('tags', []):
            continue
        group = entry.get('class')
        if group not in ALWAYS and group not in CLASS_PATHS:
            raise ValueError(f"{entry['host']}: unknown class {group}")
        commands = entry.get('run', [])
        for command in [commands] if isinstance(commands, str) else commands:
            guest = resolve_entry(entry)[0][1]
            if command.partition(' ')[0] != guest or command.splitlines() != [command]:
                raise ValueError(f"invalid run: {command!r}")
            suites.setdefault(group, []).append((Path(guest).stem, command))

    for group, cases in suites.items():
        lines = ['set +e', 'set OS32_TEST_FAILED=0']
        for i, (name, command) in enumerate(cases):
            lines.extend([command, f'if $? == 0 goto next{i}',
                          f'echo {group}: FAIL {name}', 'set OS32_TEST_FAILED=1',
                          f':next{i}'])
        # source returns the last command's status. exit closes sh.bin.
        lines.extend(['if x$OS32_TEST_FAILED != x0 goto fail', 'unset OS32_TEST_FAILED',
                      f'echo {group}: PASS {len(cases)}', 'goto end', ':fail', 'unset OS32_TEST_FAILED',
                      f'echo {group}: FAIL', '/sbin/t_exit.bin -q 1',
                      ':end'])
        if len(lines) > 128 or any(len(line.encode()) > 255 for line in lines):
            raise ValueError(f'{group}: script exceeds shell limits')
        yield group, '\n'.join(lines) + '\n'


def has_userland(root, source):
    return (Path(root) / source / 'Makefile').is_file()


def userland_commands(root, source, name='commands'):
    if not has_userland(root, source):
        return []
    if source == 'apps':
        return [line.split()[0].split('/')[0]
                for line in (Path(root) / source / 'app.conf').read_text().splitlines()
                if line.strip() and not line.lstrip().startswith('#')]
    names = Path(root) / source / name
    commands = names.read_text().split() if names.is_file() else []
    if not commands:
        sys.exit('os32-userland is out of date: run git submodule update --init os32-userland')
    return commands


def load_merged(relpaths=None, include_host_only=False, machine='pc98', dirs=None, write_scripts=False, root=PROJ_DIR):
    """層ごとの配備定義をマージして返す。1 つも無ければ None。

    boot: と filesystem.directories: はカーネル層 (build/core.yaml) が持つ。
    filesystem.files: は全マニフェストを読み込み順に連結する。
    """
    dirs = machine_dirs(machine, dirs)
    merged = {'filesystem': {'directories': [], 'files': []}}
    found = False
    paths = DEPLOY_MANIFESTS if relpaths is None else \
        [os.path.join(PROJ_DIR, p) for p in relpaths]
    for path in paths:
        if not os.path.isfile(path):
            continue
        found = True
        with open(path, 'r', encoding='utf-8') as f:
            d = yaml.safe_load(f) or {}
        if 'boot' in d:
            merged['boot'] = d['boot']
        fs = d.get('filesystem') or {}
        merged['filesystem']['directories'].extend(fs.get('directories') or [])
        rel = os.path.relpath(path, PROJ_DIR)
        entries = fs.get('files') or []
        external = [e for e in entries if e.get('source')]
        keys = {(row['source'], row.get('list', 'commands')) for row in external}
        names = {key: userland_commands(root, *key) for key in keys}
        for e in entries:
            # Boot probes are exposed under /host/test only, never installed.
            if e.get('host_only') and not include_host_only:
                continue
            if machine not in e.get('machines', [machine]):
                continue
            if e.get('source'):
                for command in names[e['source'], e.get('list', 'commands')]:
                    host = host_for(e, machine, dict(dirs, command=command))
                    merged['filesystem']['files'].append(dict(
                        e, host=host, guest=e['guest'].format(command=command), _manifest=rel))
                continue
            e = dict(e, host=host_for(e, machine, dirs))
            if is_glob_entry(e):
                for row in external:
                    dest = Path(row['guest'])
                    if str(dest.parent) + '/' == e['guest']:
                        e.setdefault('exclude', []).extend(dest.name.format(command=n) for n in names[row['source'], row.get('list', 'commands')])
            e['_manifest'] = rel    # どの層の行か (検査の報告用)
            merged['filesystem']['files'].append(e)
    if not found:
        print("Error: 配備定義が 1 つも見つかりません:\n  {}".format(
            "\n  ".join(paths)), file=sys.stderr)
        return None
    files = merged['filesystem']['files']
    for group, content in test_scripts(files):
        host = Path(dirs['out']) / 'test' / (group + '.sh')
        if write_scripts:
            host.parent.mkdir(parents=True, exist_ok=True)
            host.write_text(content, encoding='utf-8')
        files.append(dict(host=str(host), guest='/test/', tags=['test'], _manifest='userland/deploy.yaml'))
    return merged


def is_glob_entry(entry):
    """files: の 1 行が glob か (type: glob、または host に * を含む)"""
    return entry.get('type') == 'glob' or '*' in entry['host']


def root_files(plan, name, entries, machine, dirs):
    """起動一覧を指定順に解決。過去の版の入力も扱うので作業木の glob に頼らない。"""
    from fnmatch import fnmatchcase

    guests = plan['roots'][name]['add']
    rows = list(entries)
    for package in plan.get('packages', {}).values():
        if machine in package.get('machines', [machine]):
            rows.extend(package.get('files', []))
    rows.extend(plan.get('fd', {}).get('only', []))
    hosts = {}
    for row in rows:
        guest = row.get('guest', row.get('fd'))
        if not guest or machine not in row.get('machines', [machine]):
            continue
        if guest in guests:
            hosts.setdefault(guest, host_for(row, machine, dirs))
        elif guest.endswith('/'):
            pattern = host_for(row, machine, dirs)
            for dest in guests:
                base = os.path.basename(dest)
                if (dest == guest + base and base not in row.get('exclude', [])
                        and fnmatchcase(base, os.path.basename(pattern))):
                    hosts.setdefault(dest, os.path.join(os.path.dirname(pattern), base))
    names = {row['guest']: row['root'] for row in plan['roots'][name].get('rename', [])}
    return {names.get(guest, guest): hosts[guest] for guest in guests}


def host_only_paths():
    """Guest paths excluded even when copying the already populated HostDrv."""
    merged = load_merged(include_host_only=True)
    if merged is None:
        raise RuntimeError('deployment manifests unavailable')
    return {guest for entry in merged['filesystem']['files'] if entry.get('host_only')
            for _host, guest in resolve_entry(entry)}


def resolve_entry(entry, proj_dir=PROJ_DIR):
    """files: の 1 行を [(host のプロジェクト相対パス, ゲストパス), ...] に展開する

    配備側 (nhd_deploy / hostdrv_deploy) と同じ解釈:
      - glob は一致したファイルごと。exclude: はベース名で外す
      - guest が '/' で終わればホストのベース名を足す
      - 実ファイル指定はファイルが無くても 1 件返す (欠損の扱いは呼び手が決める)
    """
    host = entry['host']
    guest = entry['guest']
    exclude = entry.get('exclude') or []
    out = []
    if is_glob_entry(entry):
        for fpath in sorted(glob.glob(os.path.join(proj_dir, host))):
            base = os.path.basename(fpath)
            if base in exclude or not os.path.isfile(fpath):
                continue
            rel = os.path.relpath(fpath, proj_dir).replace(os.sep, '/')
            out.append((rel, guest + base if guest.endswith('/') else guest))
    else:
        base = os.path.basename(host)
        out.append((host, guest + base if guest.endswith('/') else guest))
    return out


if __name__ == '__main__' and sys.argv[1:2] == ['--scripts']:
    load_merged(CORE_MANIFEST_RELPATHS, machine=sys.argv[2], dirs={'out': sys.argv[3]}, write_scripts=True)
elif __name__ == '__main__':
    root = Path(PROJ_DIR)
    (root / READY).write_text(json.dumps(external_inputs(root)) + '\n')
else:
    DEPLOY_MANIFESTS = deploy_paths(PROJ_DIR)
