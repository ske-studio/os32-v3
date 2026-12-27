#!/usr/bin/env python3
"""Build validated private nano members and adapter; never mutate libc.a."""
import argparse
import hashlib
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
import check_nano_inputs as inputs


def build(nano, output, crt):
    ledger = nano.select(json.loads(inputs.LEDGER.read_text()))
    nano.check(ledger)
    inputs.sdk_inputs(ledger)
    libc, _ = nano.libraries()
    output.mkdir(parents=True, exist_ok=True)
    spec = ledger['sdk_build']
    objects = []
    for member in spec['members']:
        obj = output / member
        obj.write_bytes(nano.command('ar', 'p', libc, member))
        flags = ['--redefine-sym=' + a + '=' + b for a, b in spec['renames'].items()]
        nano.command('objcopy', *flags, obj)
        objects.append(obj)
    obj = output / 'nano_adapter.o'
    nano.command('gcc', '-std=gnu11', '-Os', '-ffreestanding', '-fno-builtin',
                   '-Wall', '-Wextra', '-Werror', '-Wno-attributes', '-Werror=vla', *nano.abi,
                   '-fno-pie', '-fno-stack-protector',
                   '-I' + str(ROOT / 'sdk/allocator'), '-I' + str(ROOT / 'sdk/include/os32'),
                   '-include', str(ROOT / 'sdk/include/os32/os32_unit_stamp.h'),
                   '-c', ROOT / 'sdk/allocator/nano_adapter.c', '-o', obj)
    objects.append(obj)
    archive = output / 'libos32nano.a'
    archive.unlink(missing_ok=True)
    nano.command('ar', 'rcsD', archive, *objects)
    digest = lambda data: hashlib.sha256(data).hexdigest()
    receipt = {'target': nano.target, 'abi': nano.abi,
               'inputs': nano.inventory(ledger), 'adapter': digest(obj.read_bytes()),
               'nano': {member: digest((output / member).read_bytes()) for member in spec['members']},
               'crt': digest(crt.read_bytes()),
               'sbrkr': digest(nano.command('ar', 'p', libc, 'libc_a-sbrkr.o'))}
    archive.with_suffix('.json').write_text(json.dumps(receipt, indent=2) + '\n')
    return archive


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', required=True, choices=inputs.target_profile.PROFILES)
    parser.add_argument('--cross-dir', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--crt', type=Path, required=True)
    args = parser.parse_args()
    print(build(inputs.Nano(args.target, args.cross_dir), args.output, args.crt))
