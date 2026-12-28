#!/usr/bin/env python3
"""
mkshlib.py — 共有ライブラリ (OS32X_FLAG_SHLIB) の先頭ページを検算し、
             OS32X ヘッダを付けて `*.shlib` を出す。票 C3。

やること:

  1. **番号表の突き合わせ** (`--check` 単独でも実行可)
     `userland/rust/libos32gui/src/shlib.rs` の `global_asm!` にある
     `.long os32gui_*` の並び順と、`sdk/rust/os32api/src/gui/stub.rs` の
     `E_* = <番号>` を突き合わせる。ここがずれると、アプリは黙って別の関数へ
     飛ぶ (メモリ os32-verify-traps の「stale で沈黙」と同じ壊れ方)。

  2. **ヘッダの検算 / 穴埋め**
     `.shlib_hdr` 先頭 32B の magic / version / nfunc / data_vaddr /
     data_pages / text_pages を ELF から求めた値と突き合わせる。
     リンカスクリプト (`sdk/link/shlib.ld`) の絶対シンボルで既に埋まって
     いれば検算だけ、0 のままなら書き込む。
     さらに entry[i] が i 番目のシンボルのアドレスと一致するかを見る。

  3. OS32X ヘッダと末尾の再配置表 を付けて出力する (`OS32X_FLAG_SHLIB` を立てる)。
     組み立ては `sdk/os32x_hdr.py` (`sdk/mkos32x.py` と共通)。`kapi_data_off` は
     ELF の `.os32_kapi_layout` (os32api の刻印) から取り、無ければ失敗する。
     `min_api_ver` は 63 未満なら 63 に引き上げる (票 TASK_KAPI_DATA_FIELDS)。

使い方:
    python3 tools/mkshlib.py <in.raw> <out.shlib> --elf <lib.elf> --alt <alt.raw> [--api VER] [--table lib.rs]
    python3 tools/mkshlib.py --check            # 番号表の突き合わせだけ
"""

import json
import os
import re
import struct
import zlib
import sys

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(REPO, 'sdk'))
import os32x_hdr as H  # noqa: E402  (OS32X ヘッダ v3 の共通モジュール)

OS32X_FLAG_SHLIB = H.OS32X_FLAG_SHLIB

# --- OS32ShlibHeader ---
OS32_SHLIB_MAGIC = 0x42494C53     # 'SLIB'
OS32_SHLIB_HDR_SIZE = 4096
OS32_SHLIB_ENTRY_OFF = 32
OS32_SHLIB_MAX_FUNC = (OS32_SHLIB_HDR_SIZE - OS32_SHLIB_ENTRY_OFF) // 4

LINK_BASE = 0
PAGE = 4096

SHLIB_RS = os.path.join(REPO, 'userland', 'rust', 'libos32gui', 'src', 'shlib.rs')
STUB_RS = os.path.join(REPO, 'sdk', 'rust', 'os32api', 'src', 'gui', 'stub.rs')
PROTO_RS = os.path.join(REPO, 'sdk', 'rust', 'os32api', 'src', 'gui', 'proto.rs')


# ====================================================================
#  1. 番号表の突き合わせ
# ====================================================================

def parse_asm_table(path):
    """Rust の global_asm! から (names, version, nfunc) を取り出す。"""
    with open(path, 'r', encoding='utf-8') as f:
        src = f.read()
    m = re.search(r'global_asm!\s*\(\s*r#"(.*?)"#\s*\)', src, re.S)
    if not m:
        raise SystemExit(f"mkshlib: {path} に global_asm! が見つかりません")
    body = m.group(1)
    # The header and entries use either one .long per word or comma-separated words.
    words = [word.strip() for row in re.findall(r'^\s*\.long\s+([^/\n]+)', body, re.M)
             for word in row.split(',')]
    names = words[OS32_SHLIB_ENTRY_OFF // 4:]
    if not names:
        raise SystemExit(f"mkshlib: {path} の表に関数がありません")
    return names, int(words[1]), int(words[2])


def parse_stub_consts(path):
    """stub.rs から {番号: E_名} と SHLIB_NFUNC を取り出す。"""
    with open(path, 'r', encoding='utf-8') as f:
        src = f.read()
    idx = {}
    for name, val in re.findall(r'^pub const (E_[A-Z0-9_]+): usize = (\d+);', src, re.M):
        v = int(val)
        if v in idx:
            raise SystemExit(f"mkshlib: {path}: 番号 {v} が {idx[v]} と {name} で重複")
        idx[v] = name
    m = re.search(r'^pub const SHLIB_NFUNC: usize = (\d+);', src, re.M)
    return idx, int(m.group(1)) if m else None


def sym_to_const(sym):
    """os32gui_fill_rect -> E_FILL_RECT (例外は下の表)。"""
    special = {
        'os32gui_shlib_init': 'E_SHLIB_INIT',
        'os32gui_client_init': 'E_CLIENT_INIT',
    }
    if sym in special:
        return special[sym]
    return 'E_' + sym[len('os32gui_'):].upper()


def parse_proto_version(path):
    """proto.rs の GUI_PROTO_VERSION。"""
    with open(path, 'r', encoding='utf-8') as f:
        m = re.search(r'^pub const GUI_PROTO_VERSION: u16 = (\d+);', f.read(), re.M)
    return int(m.group(1)) if m else None


def check_table(verbose=True):
    names, ver, nfunc = parse_asm_table(SHLIB_RS)
    consts, stub_nfunc = parse_stub_consts(STUB_RS)
    proto_ver = parse_proto_version(PROTO_RS)
    errs = []

    if proto_ver is None:
        errs.append("proto.rs から GUI_PROTO_VERSION が読めません")
    elif ver != proto_ver:
        errs.append(
            f"shlib.rs のヘッダ version={ver} が GUI_PROTO_VERSION={proto_ver} と違います "
            f"(版を上げたら global_asm! の `.long <version>` も直すこと。"
            f"ここがずれると全アプリが起動を拒みます)")

    if nfunc is not None and nfunc != len(names):
        errs.append(f"shlib.rs: nfunc={nfunc} だが .long の本数は {len(names)}")
    if stub_nfunc is not None and stub_nfunc != len(names):
        errs.append(f"stub.rs: SHLIB_NFUNC={stub_nfunc} だが表は {len(names)} 本")
    if len(names) > OS32_SHLIB_MAX_FUNC:
        errs.append(f"表が先頭ページに入りません ({len(names)} > {OS32_SHLIB_MAX_FUNC})")

    for i, sym in enumerate(names):
        want = sym_to_const(sym)
        got = consts.get(i)
        if got is None:
            errs.append(f"#{i} {sym}: stub.rs に番号 {i} の定数がありません")
        elif got != want:
            errs.append(f"#{i} {sym}: stub.rs の番号 {i} は {got} (期待 {want})")

    extra = sorted(k for k in consts if k >= len(names))
    for k in extra:
        errs.append(f"stub.rs の {consts[k]} = {k} に対応する表の項目がありません")

    if errs:
        print("mkshlib: ジャンプ表の番号がずれています —", file=sys.stderr)
        for e in errs:
            print("  " + e, file=sys.stderr)
        return None
    if verbose:
        print(f"  mkshlib: 番号表 OK ({len(names)} 本, version={ver})")
    return names, ver, len(names)


# ====================================================================
#  2. ELF (32bit) の最小リーダ
# ====================================================================

class Elf32(H.Elf32):
    """共通モジュールの ELF リーダ。失敗は mkshlib の終了に揃える。"""

    def __init__(self, path):
        try:
            super().__init__(path)
        except H.HeaderError as e:
            raise SystemExit(f"mkshlib: {e}")


# ====================================================================
#  3. 本体
# ====================================================================

def die(msg):
    print(f"mkshlib: {msg}", file=sys.stderr)
    sys.exit(1)


def sound_table(path):
    with open(path, encoding='ascii') as f:
        entries = [line.split()[1] for line in f if line.startswith(('SND_ENTRY ', 'SND_RESERVED '))]
    if not 0 < len(entries) <= OS32_SHLIB_MAX_FUNC or len(set(entries)) != len(entries):
        die("invalid sound entry table")
    with open(os.path.join(REPO, 'sdk/include/os32/os32_sndl_table.h'), encoding='ascii') as f:
        source = f.read()
    stub = re.findall(r'^    SNDL_E_([A-Z0-9_]+),$', source, re.M)
    if entries != ['sndl_' + name.lower() for name in stub]:
        die("sound SDK and library entry order differ")
    version = re.search(r'^#define SNDL_TABLE_VERSION (\d+)$', source, re.M)
    if not version:
        die("missing sound SDK table version")
    return entries, int(version[1]), len(entries)


def c_table(path):
    with open(path, encoding='utf-8') as source:
        text = source.read().replace('\\\n', ' ')
    version = re.search(r'^#define (\w+)_SHLIB_VERSION (\d+)$', text, re.M)
    if not version:
        die("missing C table version")
    entries = re.search(r'^#define ' + version[1] + r'_ENTRIES\(X\) (.*)$', text, re.M)
    count = entries[1].count('X(') if entries else 0
    if not 0 < count <= OS32_SHLIB_MAX_FUNC:
        die("invalid C entry table")
    return [], int(version[2]), count


def gui_probe_table(path):
    """Independent test exports, packed at the regular GUI base."""
    with open(path, encoding='ascii') as source:
        table = json.load(source)
    names = [entry['symbol'] for entry in table['entries']]
    if (not 0 < len(names) <= OS32_SHLIB_MAX_FUNC or len(set(names)) != len(names)
            or any(not re.fullmatch(r'[A-Za-z_]\w*', name) for name in names)
            or table['entries'][0]['signature'] != 'init'):
        die("invalid GUI probe export definition")
    return names, table['version'], len(names)


def main():
    argv = sys.argv[1:]
    if not argv or argv[0] == '--check':
        if not check_table():
            sys.exit(1)
        _, version, count = sound_table(os.path.join(REPO, 'userland/lib/snd/entries.inc'))
        print(f"  mkshlib: sound table OK ({count} entries, version={version})")
        return
    if len(argv) < 2:
        print(__doc__)
        sys.exit(1)

    cmd_names = imports_path = None
    alt_path = None
    in_path, out_path = argv[0], argv[1]
    elf_path = None
    entries = None
    c_header = None
    gui_probe = None
    table = None
    target = "x86-pc98"
    min_api = 1
    i = 2
    while i < len(argv):
        if argv[i] == '--elf' and i + 1 < len(argv):
            elf_path = argv[i + 1]
            i += 2
        elif argv[i] == '--alt' and i + 1 < len(argv):
            alt_path = argv[i + 1]
            i += 2
        elif argv[i] == '--names' and i + 1 < len(argv):
            cmd_names = ['os32_cmd_init'] + argv[i + 1].split()
            i += 2
        elif argv[i] == '--imports' and i + 1 < len(argv):
            imports_path = argv[i + 1]
            i += 2
        elif argv[i] == '--entries' and i + 1 < len(argv):
            entries = argv[i + 1]
            i += 2
        elif argv[i] == '--c-table' and i + 1 < len(argv):
            c_header = argv[i + 1]
            i += 2
        elif argv[i] == '--table' and i + 1 < len(argv):
            table = argv[i + 1]
            i += 2
        elif argv[i] == '--gui-probe' and i + 1 < len(argv):
            gui_probe = argv[i + 1]
            i += 2
        elif argv[i] == '--target' and i + 1 < len(argv):
            target = argv[i + 1]
            i += 2
        elif argv[i] == '--api' and i + 1 < len(argv):
            min_api = int(argv[i + 1], 0)
            i += 2
        else:
            die(f"不明なオプション: {argv[i]}")
    if not elf_path:
        die("--elf <lib.elf> --alt <alt.raw> が要ります (ページ数と BSS をここから求めます)")

    if entries and gui_probe:
        die("--entries and --gui-probe are mutually exclusive")
    if bool(cmd_names) != bool(imports_path):
        die("--names and --imports must be used together")
    if cmd_names:
        if len(cmd_names) > OS32_SHLIB_MAX_FUNC:
            die("too many command entries")
        checked = cmd_names, 0, 0
    elif gui_probe:
        checked = gui_probe_table(gui_probe)
    elif c_header:
        checked = c_table(c_header)
    elif table:
        checked = parse_asm_table(table)
    elif entries:
        checked = sound_table(entries)
    else:
        checked = check_table()
    if checked is None:
        sys.exit(1)
    names, want_version, want_nfunc = checked

    flags = OS32X_FLAG_SHLIB
    ppc = target == "ppc-powermac"
    if ppc:
        from target_profile import PROFILES, check_elf_identity
        try:
            check_elf_identity(elf_path, PROFILES[target])
        except ValueError as e:
            die(str(e))
        flags |= H.OS32X_FLAG_PPC32
    elif target != "x86-pc98":
        die("unknown target " + target)
    elf = Elf32(elf_path)
    imports = elf.section(".os32_imports")
    if imports and imports["size"]:
        die("imports must be linked into data")
    if not ppc and elf.endian != '<':
        die("expected little-endian ELF")
    with open(in_path, 'rb') as f:
        raw = bytearray(f.read())
    # ELF との内容照合は**穴埋め (fix) の前の**中身で行う (下で先頭 32B を
    # 書き換えるので、書き換え後だと ELF と一致しなくなる)。
    raw_as_read = bytes(raw)
    if len(raw) < OS32_SHLIB_HDR_SIZE:
        die(f"{in_path} が先頭ページ (4096B) より小さい: {len(raw)}B")

    # --- ELF から本来の値を求める ---
    data_start = elf.symbols.get('__shlib_data_start')
    data_end = elf.symbols.get('__shlib_data_end')
    if data_start is None or data_end is None:
        die("__shlib_data_start / __shlib_data_end が ELF にありません "
            "(sdk/link/shlib.ld でリンクしていますか)")
    if data_start % PAGE or data_end % PAGE:
        die(f"data 範囲がページ境界にありません: {data_start:#x}..{data_end:#x}")
    if data_end < data_start:
        die("invalid data range")
    hdr_addr = elf.symbols.get('__os32_shlib_header')
    if hdr_addr != LINK_BASE:
        die(f"ヘッダが {hdr_addr!r} にあります (期待 {LINK_BASE:#x})")

    text_pages = (data_start - LINK_BASE) // PAGE
    data_pages = (data_end - data_start) // PAGE
    if text_pages <= 0 or data_start - LINK_BASE > len(raw):
        die("invalid shlib code range")

    # --- 先頭 32B の検算 / 穴埋め ---
    magic, version, nfunc, vaddr, dpages, tpages, r0, r1 = \
        struct.unpack_from(elf.endian + '8I', raw, 0)
    if magic != OS32_SHLIB_MAGIC:
        die(f"magic が違います: {magic:#x} (期待 {OS32_SHLIB_MAGIC:#x})")
    if version != want_version:
        die(f"version が違います: {version} (shlib.rs の表は {want_version})")
    if nfunc != want_nfunc:
        die(f"nfunc が違います: {nfunc} (表は {want_nfunc} 本)")

    if not alt_path:
        die("--alt is required")
    with open(alt_path, "rb") as f:
        alt = f.read()
    if len(raw_as_read) != len(alt):
        die("alternate image size differs")
    linked = raw_as_read
    if cmd_names:
        nfunc = len(names)
        alt = bytearray(alt)
        delta = struct.unpack_from(elf.endian + 'I', alt, 12)[0] - vaddr
        for image, base in ((raw, 0), (alt, delta)):
            struct.pack_into(elf.endian + 'I', image, 8, nfunc)
            for i, name in enumerate(names):
                if name not in elf.symbols:
                    die("missing command symbol: " + name)
                struct.pack_into(elf.endian + 'I', image, OS32_SHLIB_ENTRY_OFF + 4 * i,
                                 elf.symbols[name] + base)
        linked = bytes(raw)

    def fix(field, cur, want):
        if cur == want:
            return want
        if cur == 0:
            print(f"  mkshlib: {field} を {want} で埋めました")
            return want
        die(f"{field} が {cur} ですが ELF は {want} です")

    if vaddr != data_start:
        die(f"data_vaddr {vaddr:#x} != {data_start:#x}")
    dpages = fix('data_pages', dpages, data_pages)
    tpages = fix('text_pages', tpages, text_pages)
    if ppc and (r0 not in (0, H.OS32_SHLIB_PROTOCOL) or r1):
        die("invalid sound protocol or reserved field")
    struct.pack_into(elf.endian + '8I', raw, 0, OS32_SHLIB_MAGIC, version, nfunc,
                     vaddr, dpages, tpages, H.OS32_SHLIB_PROTOCOL, r1)

    # --- entry[i] が i 番目のシンボルのアドレスか ---
    bad = []
    for i, sym in enumerate(names):
        (got,) = struct.unpack_from(elf.endian + 'I', raw, OS32_SHLIB_ENTRY_OFF + i * 4)
        want = elf.symbols.get(sym)
        if want is None:
            bad.append(f"#{i} {sym}: ELF にシンボルがありません")
        elif got != want:
            bad.append(f"#{i} {sym}: entry={got:#x} だがシンボルは {want:#x}")
        elif not (LINK_BASE + PAGE <= got < data_start):
            bad.append(f"#{i} {sym}: {got:#x} が共有 .text の外です")
    if bad:
        print("mkshlib: ジャンプ表の中身が壊れています —", file=sys.stderr)
        for b in bad:
            print("  " + b, file=sys.stderr)
        sys.exit(1)

    # --- 本文 (.text/.rodata/.data) が data_end を越えていないか ---
    image_end = LINK_BASE + len(raw)
    if image_end > data_end:
        die(f"生イメージが data 範囲を越えています ({image_end:#x} > {data_end:#x})")

    # --- OS32X ヘッダ v5 (エントリは使わない: 入口はジャンプ表) ---
    #   load_addr     = LINK_BASE
    #   kapi_data_off = os32api の刻印 (票 TASK_KAPI_DATA_FIELDS)
    # Include any alignment gap before NOLOAD in the zero-filled range.
    bss = elf.symbols['__bss_end'] - image_end if ppc else elf.bss_size()
    try:
        kapi_data_off = H.read_kapi_layout(elf)
        H.check_raw_matches_elf(elf, raw_as_read, in_path)
        header = H.build_header(flags, 0, len(raw), bss, 0,
                                min_api, LINK_BASE, kapi_data_off, data_start - LINK_BASE, shlib_protocol=H.OS32_SHLIB_PROTOCOL)
    except H.HeaderError as e:
        die(str(e))
    offsets = []
    for i, (a, b) in enumerate(zip(linked, alt)):
        if a == b:
            continue
        off = i if ppc else i - 1
        if (a, b) != (0, 1) or not 0 <= off <= len(raw) - 2:
            die(f"unexpected link difference at {i:#x}: {a} -> {b}")
        offsets.append(off)

    start = elf.symbols.get('__os32_imports_start', 0)
    end = elf.symbols.get('__os32_imports_end', 0)
    if not 0 <= start <= end <= len(raw) or (end - start) % 32:
        raise H.HeaderError("invalid import section")
    imports = {}
    for off in range(start, end, 32):
        item, revision = struct.unpack_from(elf.endian + "24sI", raw, off)
        name = item.split(b'\0', 1)[0]
        if not name or len(name) == 24 or name in imports:
            raise H.HeaderError(f"invalid or duplicate import: {name!r}")
        imports[name] = struct.pack('<24sII', name, revision, off + 28)
    reloc = struct.pack(f"<{len(offsets)}I", *offsets)
    if cmd_names:
        version = zlib.crc32(raw + reloc + ' '.join(names).encode('ascii'))
        struct.pack_into(elf.endian + 'I', raw, 4, version)
        with open(imports_path, 'w') as h:
            print(f'#define OS32_CMD_VERSION {version}u', file=h)
            entries = [f'X({OS32_SHLIB_ENTRY_OFF + 4 * i}, {name})'
                       for i, name in enumerate(names[1:], 1)]
            print('#define OS32_CMD_ENTRIES(X)', ' '.join(entries), file=h)
    with open(out_path, 'wb') as f:
        f.write(header)
        f.write(raw)
        f.write(struct.pack("<4sII", b"OSLK", len(imports), len(offsets)))
        f.writelines(imports.values())
        f.write(reloc)

    print(f"  SHLIB: {os.path.basename(out_path)} "
          f"(nfunc={nfunc}, version={version}, "
          f"text_pages={tpages}, data_vaddr={vaddr:#x}, data_pages={dpages}, "
          f"raw={len(raw)}, bss={bss}, api>={H.effective_min_api(min_api)}, "
          f"kapi_data=0x{kapi_data_off:X})")


if __name__ == '__main__':
    main()
