#!/usr/bin/env python3
"""Generate the paired kdebug import tables for one target."""
import argparse
import json
from pathlib import Path
import re
import subprocess
import sys

from module_schema import CONSTANTS, SYMBOL_KINDS

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_DEF = ROOT / 'sys/kern/module/kdebug_imports.def'
KINDS = SYMBOL_KINDS
TARGETS = ("x86-pc98", "ppc-powermac")
GENERATIONS = json.loads((ROOT / 'sdk/kapi.json').read_text())['generations']
ADDRESS_IMPORTS = {"shlib_read_page"}
ABI_SYMBOL = '__os32_abi_{kapi_abi}_mem_{memory_layout}_fmt_{os32x_format}'.format(**GENERATIONS)


def hwdev_inventory(name, root=ROOT):
    """Read a literal object inventory from its authoritative make definition."""
    text = (Path(root) / 'build/hwdev.mk').read_text()
    match = re.search(r'^' + re.escape(name) + r' := ([\w ]+)$', text, re.M)
    if not match:
        raise ValueError(f'missing {name} literal inventory')
    names = tuple(match[1].split())
    if not names or len(names) != len(set(names)):
        raise ValueError(f'empty/duplicate {name} inventory')
    return names


def hwdev_gf_objects(root=ROOT):
    """Return the GF objects exclusive to hwdev."""
    names = hwdev_inventory('HWDEV_GF', root)
    # P6 links the common runner and opcode implementations into HWDEV.
    names += ('gf/runner', 'gf/save', 'gf/pll') + tuple(
        'gf/op/' + p.stem for p in sorted((Path(root)/'sys/dev/video/geforce/op/op').glob('*.c')))
    if not names or len(names) != len(set(names)):
        raise ValueError('empty/duplicate HWDEV_GF inventory')
    return names


def fnv1a(data):
    value = CONSTANTS['NAME_HASH_BASIS']
    for byte in data:
        value = ((value ^ byte) * CONSTANTS['NAME_HASH_PRIME']) & 0xffffffff
    return value


def clean_source(text):
    text = re.sub(r'/\*.*?\*/|//[^\n]*', '', text, flags=re.S)
    return re.sub(r'^\s*#.*$', '', text, flags=re.M)


def declaration(row, root):
    name = row['symbol']
    if row['kind'] == 'OP':
        return row['declaration']
    text = clean_source((root / row['source']).read_text())
    if row['kind'] == 'FUNC':
        match = re.search(r'(?m)^\s*((?:extern\s+)?[\w \t*]+\b' +
                          re.escape(name) + r'\s*\([^;{}]*\)[^;{}]*;)', text)
        if not match:
            raise ValueError(f'no function declaration: {name}')
        return re.sub(r'\s+', ' ', match[1]).strip().removeprefix('extern ')
    for match in re.finditer(r'\bextern\s+([^;{}]+);', text):
        # Data declarations may share a type ("extern u32 a, b;").
        parts = match[1].split(',')
        first = re.fullmatch(r'(.+?)([A-Za-z_]\w*)\s*(\[[^\]]*\])?\s*', parts[0])
        if not first:
            continue
        dtype = first[1].strip()
        variables = [first[2] + (first[3] or '')] + parts[1:]
        for variable in variables:
            m = re.fullmatch(r'\s*' + re.escape(name) + r'\s*(\[[^\]]*\])?\s*', variable)
            if m:
                return f'{dtype} {name}{m[1] or ""};'
    raise ValueError(f'no data declaration: {name}')


def platform_imports(document, target):
    platform = target.split('-')[1]
    return (r for r in document['imports'] if r.get('on', platform) == platform)


def import_rows(target='x86-pc98', path=DEFAULT_DEF):
    document = json.loads(Path(path).read_text())
    if document['schema'] != 3:
        raise ValueError('expected schema 3')
    rows = platform_imports(document, target)
    return [dict(r, index=i, kind=r.get('kind', 'FUNC')) for i, r in enumerate(rows)]


def load_def(path=DEFAULT_DEF, root=ROOT, target='x86-pc98'):
    entries = []
    names = set()
    for row in import_rows(target, path):
        kind = row['kind']
        symbol = row['symbol']
        if not re.fullmatch(r'[A-Za-z_]\w*', symbol):
            raise ValueError('invalid symbol')
        name = symbol if kind in ('FUNC', 'OP') else 'kdi_' + {'GETTER': 'get_', 'SETTER': 'set_', 'PTR': 'ptr_'}[kind] + symbol
        if name in names:
            raise ValueError(f'duplicate import: {name}')
        names.add(name)
        decl = declaration(row, Path(root))
        dtype = None
        array = False
        if kind not in ('FUNC', 'OP'):
            m = re.fullmatch(r'(.+?)\s+' + re.escape(symbol) + r'(\[[^\]]*\])?;', decl)
            if not m:
                raise ValueError(f'unsupported data declaration: {decl}')
            dtype = re.sub(r'\bvolatile\s+', '', m[1])
            array = bool(m[2])
            if kind == 'PTR':
                signature = f'{dtype} *{name}(void);'
            elif kind == 'GETTER':
                signature = f'{dtype} {name}(void);'
            else:
                signature = f'void {name}({dtype} value);'
        else:
            signature = decl
        entries.append(dict(row, name=name, kind_name=kind, kind=KINDS[kind],
                            type_ver=1, signature=signature, source_declaration=decl,
                            dtype=dtype, array=array))
    return entries


def abi_hash(entries):
    # Canonical complete resolved definition: names, actual types, order and flags.
    # 'source' (the file that declares it) is where it lives, not the ABI — moving a
    # file must not change the hash (TASK_SRC_LAYOUT, 2026-10-30).
    canon = [{k: v for k, v in e.items() if k != 'source'} for e in entries]
    return fnv1a((json.dumps(canon, sort_keys=True, separators=(',', ':')) + '\n').encode())


def symbols(nm, paths, undefined):
    result = set()
    for path in paths:
        args = [nm, '-u' if undefined else '--defined-only', str(path)]
        for line in subprocess.check_output(args, text=True).splitlines():
            fields = line.split()
            if len(fields) >= 2:
                result.add(fields[-1])
    return result


def import_stubs(module, entries, target):
    section = f'.section .text.{module}_imports,"ax",@progbits'
    if target == 'ppc-powermac':
        asm = [section, '.balign 4']
    elif target == 'x86-pc98':
        asm = ['/* Generated i386 cdecl tail-jumps preserve variadic calls. */'
               if module == 'kdebug' else '/* Generated i386 cdecl tail jumps, including variadic kprintf. */',
               section, '.code32']
    else:
        raise ValueError('unknown import stub target ' + target)
    for e in entries:
        n = e['name']
        slot = f'{module}_import_slots+{4*e["index"]}'
        asm += [f'.globl {n}', f'.type {n}, @function', f'{n}:']
        if target == 'ppc-powermac':
            asm += [f'    lis 12,({slot})@ha', f'    lwz 12,({slot})@l(12)',
                    '    mtctr 12', '    bctr']
        else:
            asm.append(f'    jmp *{slot}')
        asm.append(f'.size {n}, .-{n}')
    asm += ['.section .note.GNU-stack,"",@progbits']
    return asm


def generate(selected, out_dir, target='x86-pc98', stub=None):
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    headers = sorted({e['source'] for e in selected if e.get('source', '').endswith('.h')})
    common = ['/* Generated by gen_kdebug_imports.py; do not edit. */', '#include "types.h"']
    common += [f'#include "{h}"' for h in headers]
    common += sorted({e['source_declaration'] if e['kind_name'] == 'FUNC' else 'extern ' + e['source_declaration'] for e in selected if e.get('source', '').endswith('.c')})
    declarations = [e['signature'] for e in selected if e['kind_name'] != 'FUNC']
    header = common + declarations
    header += [f'#define KDEBUG_IMPORT_COUNT {len(selected)}', f'#define KDEBUG_ABI_GEN 0x{abi_hash(selected):08x}u']
    header += ['#include "sys/kern/module/module_image.h"',
               'extern void (*const kdebug_kexports[])(void);',
               'extern const struct module_symbol_contract kdebug_import_contracts[];',
               'extern const struct module_symbol_contract kdebug_export_contracts[MODULE_OPS_SLOTS];']
    header += ['extern unsigned long kdebug_import_slots[KDEBUG_IMPORT_COUNT];']
    (out / 'kdebug_imports.h').write_text('#ifndef KDEBUG_IMPORTS_GENERATED_H\n#define KDEBUG_IMPORTS_GENERATED_H\n' + '\n'.join(header) + '\n#endif\n')
    kernel = ['#include "kdebug_imports.h"']
    macros = ['/* Include after original headers; assignments use explicit setters. */', '#include "kdebug_imports.h"']
    for e in selected:
        kind, name, symbol = e['kind_name'], e['name'], e['symbol']
        if kind == 'FUNC' and name in ADDRESS_IMPORTS:
            macros += [f'#define KDI_INDEX_{name} {e["index"]}',
                       f'#define KDI_ADDR_{name} ((__typeof__(&{name}))(uptr)kdebug_import_slots[KDI_INDEX_{name}])']
        if kind in ('GETTER', 'SETTER', 'PTR'):
            body = f'{symbol} = value;' if kind == 'SETTER' else f'return {"&" if kind == "PTR" and not e["array"] else ""}{symbol};'
            if symbol == 'ktime_clamp_count':
                kernel += ['#ifndef KTIME_CLAMP_DIAG', e['signature'][:-1] + ' { return 0; }', '#else']
            kernel.append(e['signature'][:-1] + ' { ' + body + ' }')
            if symbol == 'ktime_clamp_count':
                kernel.append('#endif')
            if kind != 'SETTER':
                call = ('*' if kind == 'PTR' and not e['array'] else '') + name + '()'
                macros.append(f'#define {symbol} ({call})')
    macros += ['#define ksel_pass (kdi_get_kselftest_pass())', '#define ksel_fail (kdi_get_kselftest_fail())']
    kernel += ['void (*const kdebug_kexports[])(void) = {']
    kernel += [f'    (void (*)(void)){e["name"]},' for e in selected]
    kernel += ['};', 'const unsigned long kdebug_abi_gen = KDEBUG_ABI_GEN;', 'const unsigned long kdebug_kexport_count = KDEBUG_IMPORT_COUNT;']
    kernel += ['const struct module_symbol_contract kdebug_import_contracts[] = {']
    kernel += [f'    {{0x{fnv1a(e["name"].encode()):08x}u, {e["type_ver"]}, {e["kind"]}}},' for e in selected]
    kernel += ['};', 'const struct module_symbol_contract kdebug_export_contracts[MODULE_OPS_SLOTS] = {']
    from mkmod import OPS_NAMES
    slots = range(1, len(OPS_NAMES) + 1)
    kernel += [f'    [{slot - 1}] = {{0x{fnv1a(OPS_NAMES[slot - 1].encode()):08x}u, 1, 0}},' for slot in slots]
    kernel += ['};']
    (out / 'kdebug_kexports.c').write_text('\n'.join(kernel) + '\n')
    (out / 'kdebug_import_macros.h').write_text('\n'.join(macros) + '\n')
    (out / 'kdebug_import_slots.c').write_text('#include "kdebug_imports.h"\nunsigned long kdebug_import_slots[KDEBUG_IMPORT_COUNT]\n__attribute__((section(".data.kdebug_import_slots"), aligned(4))) = {0};\n')
    asm = import_stubs('kdebug', selected, target)
    (stub or out / 'kdebug_import_stubs.S').write_text('\n'.join(asm) + '\n')
    metadata = {'module_abi_gen': abi_hash(selected), 'count': len(selected), 'imports': selected}
    (out / 'kdebug_imports.json').write_text(json.dumps(metadata, indent=2) + '\n')
    return metadata


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--def', dest='definition', type=Path, default=DEFAULT_DEF)
    parser.add_argument('--out-dir', type=Path)
    parser.add_argument('--stub', type=Path)
    parser.add_argument('--target', choices=TARGETS, default=TARGETS[0])
    args = parser.parse_args()
    try:
        entries = load_def(args.definition, target=args.target)
        if args.out_dir:
            generate(entries, args.out_dir, args.target, args.stub)
    except (ValueError, KeyError, OSError, subprocess.CalledProcessError) as exc:
        print(f'gen_kdebug_imports: {exc}', file=sys.stderr)
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
