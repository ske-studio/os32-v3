#!/usr/bin/env python3
"""Validate every selected allocator provider, even losing duplicate inputs."""
import hashlib
import json
import re
from pathlib import Path
import subprocess

CONNECTED = {'malloc', 'free', 'calloc', 'realloc', '_malloc_r', '_free_r', '_calloc_r', '_realloc_r'}
MORECORE = {'sbrk', '_sbrk', '_sbrk_r', 'os32_nano_morecore', 'os32_nano_sbrk', 'os32_nano_crt_sbrk'}
FORBIDDEN = {'malloc_trim', '_malloc_trim_r', 'memalign', 'aligned_alloc', 'valloc', 'pvalloc', 'mallopt', 'malloc_stats',
             'mallinfo', 'malloc_usable_size', 'cfree', '_memalign_r', '_valloc_r', '_pvalloc_r',
             '_mallopt_r', '_malloc_stats_r', '_mallinfo_r', '_malloc_usable_size_r', '_cfree_r',
             '__malloc_free_list', '__malloc_sbrk_start', '__malloc_current_mallinfo'}


def selected_inputs(mapfile):
    source = Path(mapfile).read_text()
    selected = set(re.findall(r'(?m)^LOAD (.+)$', source))
    selected.update(re.findall(r'(?m)^([^\s]+\.a\([^\n)]+\))\s*(?:\n|\s)', source))
    return selected


def check(profile, prefix, mapfile, receipt):
    trusted = json.loads(Path(receipt).read_text()) if receipt else None
    if trusted is not None and (trusted['target'] != profile['prefix'].rstrip('-') or
                                trusted['abi'] != list(profile['nano_abi'])):
        raise ValueError('receipt target/ABI differs')
    tool = prefix / 'bin' / profile['prefix']
    definitions, hashes, symbols = {}, {}, {}
    shared = False
    for name in sorted(selected_inputs(mapfile)):
        match = re.fullmatch(r'(.+\.a)\((.+)\)', name)
        path = Path(match[1] if match else name)
        if not match and path.suffix != '.o':
            continue
        if path not in symbols:
            data = subprocess.check_output([str(tool) + 'nm', '-g', str(path)], text=True)
            member = None
            table = {}
            for line in data.splitlines():
                if line.endswith(':'):
                    member = line[:-1]
                    continue
                fields = line.split()
                if len(fields) == 3 and fields[1] in ('T', 'D', 'B', 'C', 'W', 'V', 'R', 'A'):
                    table.setdefault(member, []).append(fields[2])
            symbols[path] = table
        body = (subprocess.check_output([str(tool) + 'ar', 'p', str(path), match[2]])
                if match else path.read_bytes())
        hashes[name] = hashlib.sha256(body).hexdigest()
        defined = symbols[path].get(match[2] if match else None, [])
        if not match and 'os32_cmd_library' in defined:
            shared = True
            continue
        for symbol in defined:
            definitions.setdefault(symbol, []).append(name)
    if shared:
        source = Path(mapfile).read_text()
        for symbol in ('__sf', '__atexit', '__atexit0', '__global_locale', '_impure_data'):
            for name in definitions.get(symbol, []):
                reason = re.search(r'^' + re.escape(name) + r'\s+(.+)$', source, re.M)
                raise ValueError(f'static {symbol}: {name} ' + (reason[1] if reason else ''))
    for symbol in FORBIDDEN:
        if definitions.get(symbol):
            raise ValueError('unconnected nano entry/state: ' + symbol)
    if trusted is None:
        if any(symbol in definitions for symbol in CONNECTED | MORECORE) or any(
                symbol.startswith('os32_private_') for symbol in definitions):
            raise ValueError('USER allocator input requires libos32nano receipt')
        # Freestanding ELF fixtures/apps without any allocator need no archive.
        return set()
    for symbol in CONNECTED:
        providers = definitions.get(symbol, [])
        if len(providers) != 1 or hashes[providers[0]] != trusted['adapter']:
            raise ValueError('adapter provider/duplicate: ' + symbol)
    for symbol in MORECORE:
        providers = definitions.get(symbol, [])
        expected = (trusted['crt'] if symbol in ('sbrk', '_sbrk') else
                    trusted['sbrkr'] if symbol == '_sbrk_r' else trusted['adapter'])
        required = symbol in ('os32_nano_morecore', 'os32_nano_sbrk') or (
            trusted['crt'] and symbol in ('sbrk', '_sbrk', 'os32_nano_crt_sbrk'))
        if len(providers) > 1 or (required and not providers) or any(hashes[p] != expected for p in providers):
            raise ValueError('independent break provider: ' + symbol)
    # Private nano state/entries must come from the validated transformed members.
    for symbol, providers in definitions.items():
        if symbol.startswith('os32_private_'):
            if len(providers) != 1 or hashes[providers[0]] not in trusted['nano'].values():
                raise ValueError('private nano provider/duplicate: ' + symbol)
    return {name for name, digest in hashes.items() if digest in trusted['nano'].values()}


def validate_output(profile, prefix, mapfile, output, receipt):
    """A rejected link must not leave an executable artifact."""
    try:
        return check(profile, prefix, mapfile, receipt)
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError):
        Path(output).unlink(missing_ok=True)
        raise


if __name__ == '__main__':
    import argparse
    import os
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
    import target_profile
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', required=True, choices=target_profile.PROFILES)
    parser.add_argument('--cross-dir', type=Path)
    parser.add_argument('--map', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--receipt', type=Path, required=True)
    args = parser.parse_args()
    try:
        profile = target_profile.require(args.target, 'sdk')
        cross = args.cross_dir or Path(os.environ.get(profile['cross_dir'], ''))
        validate_output(profile, cross, args.map, args.output, args.receipt)
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as exc:
        parser.exit(1, 'nano link rejected: ' + str(exc) + '\n')
