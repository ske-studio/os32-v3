#!/usr/bin/env python3
"""D35 rustc wrapper: check crate inputs before LTO; stamp every native output member.
Bitcode members retain a generation/hash record, since objcopy cannot edit bitcode.
"""
import hashlib
import json
import os
import pathlib
import struct
import subprocess
import sys
import tempfile
from os32_generations import (OS32X_HDR_VERSION, OS32_KAPI_ABI_GENERATION,
                              OS32_MEMORY_LAYOUT_GENERATION, OS32_SHLIB_PROTOCOL)

GEN = [OS32X_HDR_VERSION, OS32_KAPI_ABI_GENERATION, OS32_MEMORY_LAYOUT_GENERATION, OS32_SHLIB_PROTOCOL]


def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()


def check_target(args, kernel_specs=None):
    """Before any compiler starts: the SDK target (OS32_SDK_TARGET, default x86-pc98)
    must support the SDK, and a target-spec JSON must be the one its profile names.
    Host builds of build scripts carry no JSON target and pass through."""
    import target_profile
    target = os.environ.get('OS32_SDK_TARGET', 'x86-pc98')
    try:
        if kernel_specs is not None and target in kernel_specs:
            spec = kernel_specs[target]
        elif target == 'ppc-powermac' and os.environ.get('OS32_PPC_RESIDENT') == '1':
            spec = 'powerpc-os32-none.json'
        else:
            spec = pathlib.PurePosixPath(target_profile.sdk_values(target)['rust']).name
    except ValueError as error:
        raise SystemExit('rustc_stamp: ' + str(error))
    # rustc reads `@path` as one argument per line; look inside before it does.
    expanded = []
    for arg in args:
        if arg.startswith('@'):
            try:
                expanded += pathlib.Path(arg[1:]).read_text().splitlines()
            except (OSError, UnicodeDecodeError) as error:
                raise SystemExit('rustc_stamp: unreadable argument file %s: %s' % (arg[1:], error))
        else:
            expanded.append(arg)
    args = expanded
    for i, arg in enumerate(args):
        value = None
        if arg == '--target' and i + 1 < len(args):
            value = args[i + 1]
        elif arg.startswith('--target='):
            value = arg.split('=', 1)[1]
        if value and value.endswith('.json') and pathlib.PurePath(value).name != spec:
            raise SystemExit('rustc_stamp: target spec %s is not the %s SDK target %s'
                             % (value, target, spec))


def compile_crate(compiler, args, out, suffix):
    # extra-filename also prefixes archive members and enters Rust metadata.
    # Give rustc a private output directory, then restore Cargo's cache names
    # for all outputs, including simultaneous staticlib and rlib builds.
    with tempfile.TemporaryDirectory(dir=out) as td:
        args[args.index('--out-dir') + 1] = td
        args[args.index('extra-filename=' + suffix)] = 'extra-filename='
        result = subprocess.run([compiler, *args], text=True, capture_output=True)
        if not result.returncode:
            for path in pathlib.Path(td).iterdir():
                dest = out / (path.stem + suffix + path.suffix)
                path.replace(dest)
                # Cargo consumes rustc's JSON artifact notifications.
                result.stderr = result.stderr.replace(str(path), str(dest))
        return result


def main(kernel_specs=None):
    compiler, *args = sys.argv[1:]
    check_target(args, kernel_specs)
    if '--out-dir' not in args or '--crate-name' not in args or '--emit' not in ' '.join(args):
        return subprocess.call([compiler, *args])
    for i, arg in enumerate(args[:-1]):
        if arg == '--extern' and '=' in args[i + 1]:
            dep = pathlib.Path(args[i + 1].split('=', 1)[1])
            if dep.exists():
                record = dep.with_name(dep.name + '.generations.json')
                if not record.exists():
                    raise SystemExit(f'rustc_stamp: missing crate generation record: {dep}')
                data = json.loads(record.read_text())
                if data['generations'] != GEN or data['sha256'] != digest(dep):
                    raise SystemExit(f'rustc_stamp: stale crate before LTO: {dep}')
    out = pathlib.Path(args[args.index('--out-dir') + 1])
    crate = args[args.index('--crate-name') + 1]
    suffix = next((a.split('=',1)[1] for a in args if a.startswith('extra-filename=')), '')
    # Cargo hashes absolute paths for dependencies outside a workspace. Keep its
    # cache filenames, but give in-tree target crates a relocatable symbol identity.
    root = os.environ.get('OS32_SOURCE_ROOT')
    manifest = pathlib.Path(os.environ.get('CARGO_MANIFEST_DIR', '.'))
    local = root and manifest.is_relative_to(root) and '--target' in args
    if local:
        identity = [os.environ['CARGO_PKG_NAME'], os.environ['CARGO_PKG_VERSION'],
                    pathlib.Path(args[args.index('--target') + 1]).name]
        identity.extend(args[i + 1] for i, arg in enumerate(args) if arg == '--cfg')
        for i, arg in enumerate(args):
            if arg.startswith('metadata=') and args[i - 1] == '-C':
                args[i] = 'metadata=' + json.dumps(identity)
    kinds = {args[i + 1] for i, arg in enumerate(args[:-1]) if arg == '--crate-type'}
    if local and suffix and kinds and kinds <= {'lib', 'rlib', 'staticlib'}:
        result = compile_crate(compiler, args, out, suffix)
    else:
        result = subprocess.run([compiler, *args], text=True, capture_output=True)
    if result.returncode:
        sys.stdout.write(result.stdout)
        sys.stderr.write(result.stderr)
        return result.returncode
    for archive in list(out.glob('lib' + crate + suffix + '.rlib')) + list(out.glob('lib' + crate + suffix + '.a')):
        records = []
        with tempfile.TemporaryDirectory(prefix='os32-rust-') as td:
            tmp = pathlib.Path(td)
            stamp = tmp / 'note'
            ppc = os.environ.get('OS32_SDK_TARGET') in ('ppc-powermac', 'ppc-powermac-kernel')
            prefix = 'powerpc-elf-' if ppc else 'i386-elf-'
            stamp.write_bytes(struct.pack('>4I' if ppc else '<4I', *GEN))
            members = subprocess.check_output([prefix + 'ar', 't', str(archive)], text=True).splitlines()
            for member in members:
                raw = subprocess.check_output([prefix + 'ar', 'p', str(archive), member])
                obj = tmp / member
                obj.write_bytes(raw)
                if raw.startswith(b'\x7fELF'):
                    subprocess.run([prefix + 'objcopy', '--remove-section=.os32_generations',
                                    '--add-section=.os32_generations=' + str(stamp),
                                    '--set-section-flags=.os32_generations=readonly', str(obj)], check=True)
                    subprocess.run([prefix + 'ar', 'rD', str(archive.resolve()), str(obj)], check=True,
                                   stdout=subprocess.DEVNULL)
                records.append({'member': member, 'sha256': digest(obj), 'native': raw.startswith(b'\x7fELF')})
        archive.with_name(archive.name + '.generations.json').write_text(json.dumps(
            {'generations': GEN, 'sha256': digest(archive), 'members': records}, indent=2) + '\n')
    for meta in out.glob('lib' + crate + suffix + '.rmeta'):
        meta.with_name(meta.name + '.generations.json').write_text(json.dumps(
            {'generations': GEN, 'sha256': digest(meta), 'members': []}) + '\n')
    sys.stdout.write(result.stdout)
    sys.stderr.write(result.stderr)
    return 0


if __name__ == '__main__':
    sys.exit(main())
