#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Compare memmap.h with captured guest PTs (pt0.json ... pt7.json).

Usage: python3 tools/memmap_audit_live.py SNAPSHOT_DIR [--root DEPLOYED_TREE]
Each JSON is an emu_read_mem response with a 4096-byte `hex` member.
Use the ELF/header from the deployed build, not another worktree's artifacts.
Capture 4 bytes at paging_shell_guard as shell_guard.json or pass --shell-guard.
Also capture the 4 bytes at paging_sqlite_stack_guard as sqlite_stack_guard.json,
or pass --sqlite-guard with the address printed by the same boot's [sqlite] log
(0 when no stack was allocated).
"""
import argparse
import json
import struct
from pathlib import Path

from gen_memmap import Macros, read_defines, read_elf, layout_header_defects

ROOT = Path(__file__).resolve().parents[1]
PAGE = 4096


def pte_all(directory, count):
    out = {}
    for i in range(count):
        raw = bytes.fromhex(json.loads((directory / f'pt{i}.json').read_text())['hex'])
        for j, entry in enumerate(struct.unpack('<1024I', raw)):
            out[(i * 1024 + j) * PAGE] = entry
    return out


def checks(k, symbols, sqlite_guard, g):
    """Inclusive intervals; every changing address comes from this build."""
    page_end = PAGE - 1
    # Page-aligned array containing the USER table and syscall code.
    tramp = symbols['ring3_tramp_raw']
    ranges = [
        ("カーネル (trampoline 前)", k['KERNEL_LOAD_ADDR'], tramp - 1, 1, 0),
        ("KAPI trampoline", tramp, tramp + 2 * PAGE - 1, 1, 1),
        ("カーネル (trampoline 後)", tramp + 2 * PAGE, symbols['__bss_end'] - 1, 1, 0),
        ("カーネルヒープ", k['KHEAP_BASE'], k['KHEAP_BASE'] + k['KHEAP_SIZE'] - 1, 1, 0),
        ("KAPI テーブル", k['KHEAP_BASE'] + k['KHEAP_SIZE'], k['MEM_SHM_GUARD_LO'] - 1, 1, 0),
        ("SHM 前方 guard", k['MEM_SHM_GUARD_LO'], k['MEM_SHM_GUARD_LO'] + page_end, 0, None),
        ("SHM", k['MEM_SHM_BASE'], k['MEM_SHM_END'], 1, 1),
        ("SHM 後方 guard", k['MEM_SHM_GUARD_HI'], k['MEM_SHM_GUARD_HI'] + page_end, 0, None),
        ("固定 paging guard", k['MEM_FIXED_PAGING_GUARD_BASE'], k['MEM_FIXED_PAGING_BASE'] - 1, 0, None),
        ("固定 paging 枠", k['MEM_FIXED_PAGING_BASE'], k['MEM_FIXED_PAGING_FRAME_END'] - 1, 1, 0),
        ("kernel stack guard", k['MEM_STACK_GUARD'], k['MEM_STACK_GUARD_END'], 0, None),
        ("kernel stack", k['MEM_KSTACK_BASE'], k['MEM_KSTACK_BASE'] + k['MEM_KSTACK_SIZE'] - 1, 1, 0),
        ("shell image/sbrk/exec_heap", k['MEM_SHELL_LOAD_ADDR'], g - 1, 1, 0),
        ("shell stack guard", g, g + page_end, 0, None),
        ("shell stack", g + PAGE, g + page_end + k['MEM_SHELL_STACK_SIZE'], 1, 0),
    ]
    lo, hi = k['MEM_SHM_RESV_START'], k['MEM_SHM_RESV_END']
    if sqlite_guard and lo <= sqlite_guard <= hi:
        if lo < sqlite_guard:
            ranges.append(("SLACK (guard 前)", lo, sqlite_guard - 1, 1, 0))
        if sqlite_guard + PAGE <= hi:
            ranges.append(("SLACK (guard 後)", sqlite_guard + PAGE, hi, 1, 0))
    else:
        ranges.append(("SLACK", lo, hi, 1, 0))
    if sqlite_guard:
        ranges.append(("SQLite stack guard", sqlite_guard, sqlite_guard + page_end, 0, None))
    return ranges


def show(ptes, lo, hi, want_p, want_us):
    """Missing captures are failures, even for an expected NP guard."""
    runs = []
    for address in range(lo & ~(PAGE - 1), hi + 1, PAGE):
        entry = ptes.get(address)
        attr = None if entry is None else (entry & 1, (entry >> 1) & 1, (entry >> 2) & 1)
        if runs and runs[-1][2] == attr:
            runs[-1][1] = address
        else:
            runs.append([address, address, attr])
    bad = 0
    for start, end, attr in runs:
        failed = attr is None or attr[0] != want_p or (want_us is not None and attr[2] != want_us)
        bad += failed
        seen = 'PT missing' if attr is None else 'P=%d RW=%d US=%d' % attr
        print(f'  {start:08x}-{end + PAGE - 1:08x} {seen}' + (' FAIL' if failed else ''))
    return bad


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('snapshot_dir', type=Path)
    parser.add_argument('--root', type=Path, default=ROOT)
    parser.add_argument('--sqlite-guard', type=lambda value: int(value, 0))
    parser.add_argument('--shell-guard', type=lambda value: int(value, 0))
    args = parser.parse_args()
    shell = args.shell_guard
    if shell is None:
        capture = args.snapshot_dir / 'shell_guard.json'
        if not capture.exists():
            parser.error('capture paging_shell_guard or pass --shell-guard')
        shell, = struct.unpack('<I', bytes.fromhex(json.loads(capture.read_text())['hex']))
    if shell % PAGE:
        parser.error('shell guard must be page aligned')
    guard = args.sqlite_guard
    if guard is None:
        capture = args.snapshot_dir / 'sqlite_stack_guard.json'
        if not capture.exists():
            parser.error('capture paging_sqlite_stack_guard or pass --sqlite-guard')
        guard, = struct.unpack('<I', bytes.fromhex(json.loads(capture.read_text())['hex']))
    if guard % PAGE:
        parser.error('SQLite guard must be page aligned')
    elf = args.root / 'build/out/kernel.elf'
    header = args.root / 'build/out/memmap_layout.h'
    defects = layout_header_defects(args.root, elf, header)
    if defects:
        parser.error('; '.join(defects) + '; run make kernel')
    _, symbols = read_elf(elf)
    macros = Macros(read_defines(args.root / 'sys/include/memmap.h'), symbols)
    k = {name: macros.get(name) for name in macros.defines}
    ptes = pte_all(args.snapshot_dir, k['MEM_FIXED_BOOT_PT_COUNT'])
    total = 0
    for label, lo, hi, wp, wu in checks(k, symbols, guard, shell):
        print(f'--- {label} ({lo:08x}-{hi:08x})')
        total += show(ptes, lo, hi, wp, wu)
    print(f'食い違いのある区間: {total} 件')
    return int(total != 0)


if __name__ == '__main__':
    raise SystemExit(main())
