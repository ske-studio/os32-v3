#!/usr/bin/env python3
"""
mkos32x.py - フラットバイナリに OS32X ヘッダを付加する

使い方:
    python3 mkos32x.py input.bin output.bin [オプション]

オプション:
    --elf FILE     生成したELFファイルからBSSサイズを自動検出
    --heap SIZE    要求ヒープサイズ (バイト, デフォルト: 0=64KB)
    --bss SIZE     BSSサイズ (バイト, 手動指定。--elfと併用時はelfが優先)
    --api VER      最低APIバージョン (デフォルト: 1)
    --compat-api   静的リンクの互換試験のみ、指定要求版をそのまま刻む
    --entry OFF    エントリポイントオフセット (デフォルト: 0)
    --gfx          GFXフラグを設定
    --ring3        CPL=3 (リング3) フラグを設定 (v2 M1)
    --stack SIZE   stack 要求 (0=256KiB、ページ切上げ、最低16KiB)
    --shlib        共有ライブラリフラグを設定
    --cui-only     CUI 専用フラグを設定 (GUI からの起動を断る, 票 T8-2)
    --launcher     起動要求 (launch_req) を出してよい宣言 (票 T9 D3)
    --load ADDR    リンク時のロードアドレス (--elf 指定時は ELF の .text から自動)

ヘッダ v5 (64 バイト):
    code_size は ELF の __text_end から取得する (コード・rodata・ページ埋草)。
    末尾に kapi_data_off (KernelAPI のデータ欄のオフセット) を焼く。値は ELF の
    非ロードのセクション .os32_kapi_layout (crt0 / os32api の刻印) から取る。
    **--elf は必須**で、刻印が無ければ失敗する。min_api_ver は 63 未満なら 63 に
    引き上げる (v3 の照合を持たない旧カーネルが受け入れないように)。
    ヘッダの組み立ては同じディレクトリの os32x_hdr.py (tools/mkshlib.py と共通)。
"""

import sys
import struct
import os

# 共通モジュール (sdk/os32x_hdr.py、SDK では bin/os32x_hdr.py)。
# このファイルと同じディレクトリに置く。
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import os32x_hdr as H  # noqa: E402
from target_profile import PROFILES, check_elf_identity

OS32X_FLAG_GFX = H.OS32X_FLAG_GFX
OS32X_FLAG_RING3 = H.OS32X_FLAG_RING3
OS32X_FLAG_SHLIB = H.OS32X_FLAG_SHLIB
OS32X_FLAG_CUI_ONLY = H.OS32X_FLAG_CUI_ONLY
OS32X_FLAG_LAUNCHER = H.OS32X_FLAG_LAUNCHER


def check_image_layout(elf, base, text_size, entry_offset):
    """Validate the ELF RO prefix and the flat image/BSS contract."""
    text_end = elf.symbols.get('__text_end')
    if text_end is None:
        raise H.HeaderError("missing __text_end")
    code_size = text_end - base
    if code_size <= 0 or code_size % H.PAGE_SIZE or code_size > text_size:
        raise H.HeaderError("invalid image code range")
    if not 0 <= entry_offset < code_size:
        raise H.HeaderError("entry outside code range")
    image_end = base + text_size
    if elf.symbols.get('__bss_start') != image_end:
        raise H.HeaderError("BSS start differs from image end")
    bss_end = elf.symbols.get('__bss_end')
    if bss_end != image_end + elf.bss_size():
        raise H.HeaderError("BSS end differs from image extent")
    for section in elf.sections:
        if not section['flags'] & H.SHF_ALLOC or not section['size']:
            continue
        if section['name'] not in ('.text', '.data', '.bss'):
            raise H.HeaderError("orphan alloc section: " + section['name'])
        start = section['addr']
        end = start + section['size']
        if section['type'] == H.SHT_NOBITS:
            if start < image_end or end > bss_end:
                raise H.HeaderError("alloc NOBITS section outside BSS")
        elif start < base or end > image_end:
            raise H.HeaderError("alloc section outside image")
        if section['flags'] & H.SHF_WRITE and start < text_end:
            raise H.HeaderError("writable section overlaps code range")
    return code_size


def main():
    if len(sys.argv) < 3:
        print("使い方: mkos32x.py <input.bin> <output.bin> [options]")
        print("  --elf FILE    ELFファイルからBSSサイズ自動検出")
        print("  --heap SIZE   要求ヒープサイズ (バイト)")
        print("  --bss SIZE    BSSサイズ (バイト)")
        print("  --api VER     最低APIバージョン")
        print("  --entry OFF   エントリポイントオフセット")
        print("  --gfx         GFXフラグ設定")
        print("  --ring3       CPL=3 リング3フラグ設定")
        print("  --stack SIZE  stack 要求 (0=既定)")
        print("  --shlib       共有ライブラリフラグ設定")
        print("  --cui-only    CUI 専用フラグ設定 (GUI から起動しない)")
        print("  --launcher    起動要求フラグ設定 (launch_req を呼べる, 票 T9)")
        print("  --load ADDR   ロードアドレス (--elf があれば自動検出)")
        sys.exit(1)

    input_path = sys.argv[1]
    output_path = sys.argv[2]

    # オプション解析
    stack_size = 0
    heap_size = 0
    bss_size = 0
    min_api_ver = 1
    compat_api = False
    entry_offset = 0
    load_addr = 0
    flags = 0
    elf_path = None
    target = 'x86-pc98'

    i = 3
    while i < len(sys.argv):
        if sys.argv[i] == '--stack' and i + 1 < len(sys.argv):
            stack_size = int(sys.argv[i + 1], 0)
            i += 2
        elif sys.argv[i] == '--heap' and i + 1 < len(sys.argv):
            heap_size = int(sys.argv[i + 1], 0)
            i += 2
        elif sys.argv[i] == '--bss' and i + 1 < len(sys.argv):
            bss_size = int(sys.argv[i + 1], 0)
            i += 2
        elif sys.argv[i] == '--api' and i + 1 < len(sys.argv):
            min_api_ver = int(sys.argv[i + 1], 0)
            i += 2
        elif sys.argv[i] == '--compat-api':
            compat_api = True
            i += 1
        elif sys.argv[i] == '--entry' and i + 1 < len(sys.argv):
            entry_offset = int(sys.argv[i + 1], 0)
            i += 2
        elif sys.argv[i] == '--target' and i + 1 < len(sys.argv):
            target = sys.argv[i + 1]
            i += 2
        elif sys.argv[i] == '--elf' and i + 1 < len(sys.argv):
            elf_path = sys.argv[i + 1]
            i += 2
        elif sys.argv[i] == '--gfx':
            flags |= OS32X_FLAG_GFX
            i += 1
        elif sys.argv[i] == '--ring3':
            flags |= OS32X_FLAG_RING3
            i += 1
        elif sys.argv[i] == '--cpl0':
            raise SystemExit("--cpl0 removed; rebuild as CPL=3")
        elif sys.argv[i] == '--shlib':
            flags |= OS32X_FLAG_SHLIB
            i += 1
        elif sys.argv[i] == '--cui-only':
            flags |= OS32X_FLAG_CUI_ONLY
            i += 1
        elif sys.argv[i] == '--launcher':
            flags |= OS32X_FLAG_LAUNCHER
            i += 1
        elif sys.argv[i] == '--load' and i + 1 < len(sys.argv):
            load_addr = int(sys.argv[i + 1], 0)
            i += 2
        else:
            print(f"不明なオプション: {sys.argv[i]}")
            sys.exit(1)

    # ヘッダ v5 は ELF の境界と刻印から作る。
    if not elf_path:
        print("mkos32x: --elf <file.elf> が要る (ヘッダ v5 の kapi_data_off を "
              "ELF の .os32_kapi_layout から取る)", file=sys.stderr)
        sys.exit(1)

    try:
        if target not in PROFILES:
            raise H.HeaderError('unknown target ' + target)
        if target == 'ppc-powermac':
            try:
                check_elf_identity(elf_path, PROFILES[target])
            except ValueError as e:
                raise H.HeaderError(str(e)) from e
            flags |= H.OS32X_FLAG_PPC32
        elf = H.Elf32(elf_path)
        if target != 'ppc-powermac' and elf.endian != '<':
            raise H.HeaderError(f"{elf_path} は 32bit LE の ELF ではない")

        # ELF から BSS サイズ (--bss 手動指定より優先)
        if elf.bss_size() > 0:
            bss_size = elf.bss_size()

        # ELF からエントリポイントとロードアドレス。--entry / --load で
        # 手動指定されていなければ ELF の値を使う。
        text_addr = elf.text_addr()
        if text_addr is None:
            raise H.HeaderError("missing .text")
        else:
            elf_entry = elf.e_entry - text_addr
            if elf_entry < 0:
                raise H.HeaderError("entry before .text")
            else:
                if entry_offset == 0:
                    entry_offset = elf_entry
                    if entry_offset != 0:
                        print(f"  注意: ELFからエントリオフセット自動検出: 0x{entry_offset:X}")
                if load_addr == 0:
                    load_addr = text_addr

        # KAPI データ欄の配置 (刻印が無い・食い違うなら失敗)
        kapi_data_off = H.read_kapi_layout(elf)

        # 入力ファイル読み込み。ELF と世代が違えば止める。
        with open(input_path, 'rb') as f:
            code_data = f.read()
        H.check_raw_matches_elf(elf, code_data, input_path)

        # Resident links carry the address from the kernel's generated layout.
        # The fallback accepts pre-T3 standalone SDK resident links as before.
        shell_load = elf.symbols.get('__os32_shell_load_addr', H.OS32X_SHELL_LOAD_ADDR)
        if load_addr != text_addr or load_addr not in (shell_load, H.OS32X_APP_LOAD_ADDR):
            raise H.HeaderError("load address differs from ELF/image contract")
        text_size = len(code_data)
        if stack_size < 0 or stack_size > 0x7fffffff or heap_size < 0 or heap_size > 0xffffffff:
            raise H.HeaderError("invalid heap/stack size")
        code_size = check_image_layout(elf, text_addr, text_size, entry_offset)
        orphan = elf.section(".os32_imports")
        if orphan and orphan["size"]:
            raise H.HeaderError("imports outside application data")
        start = elf.symbols.get('__os32_imports_start', load_addr) - load_addr
        end = elf.symbols.get('__os32_imports_end', load_addr) - load_addr
        if not 0 <= start <= end <= text_size or (end - start) % 32:
            raise H.HeaderError("invalid import section")
        imports = {}
        for off in range(start, end, 32):
            raw, version = struct.unpack_from(elf.endian + '24sI', code_data, off)
            name = raw.split(b'\0', 1)[0]
            if not name or len(name) == 24 or name in imports:
                raise H.HeaderError(f"invalid or duplicate import: {name!r}")
            imports[name] = struct.pack('<24sII', name, version, off + 28)
        if imports and flags & OS32X_FLAG_SHLIB:
            raise H.HeaderError("library imports are unsupported")
        if imports and load_addr != H.OS32X_APP_LOAD_ADDR:
            raise H.HeaderError("resident shell must be statically linked")
        if compat_api and (imports or flags & OS32X_FLAG_SHLIB):
            raise H.HeaderError("compatibility probe must be statically linked")
        eff_api = H.effective_min_api(min_api_ver, compat_api)
        header = H.build_header(flags, entry_offset, text_size, bss_size,
                                heap_size, min_api_ver, load_addr, kapi_data_off, code_size, stack_size, H.OS32_SHLIB_PROTOCOL if imports else 0, compat_api=compat_api)
    except H.HeaderError as e:
        print(f"mkos32x: {e}", file=sys.stderr)
        sys.exit(1)

    # 出力
    with open(output_path, 'wb') as f:
        f.write(header)
        f.write(code_data)
        if imports:
            f.write(struct.pack('<4sII', b'OSLK', len(imports), 0))
            f.writelines(imports.values())

    total = os.path.getsize(output_path)
    print(f"  OS32X: {os.path.basename(output_path)} "
          f"(text={text_size}, bss={bss_size}, heap={heap_size}, "
          f"entry=0x{entry_offset:X}, load=0x{load_addr:X}, "
          f"api>={eff_api}, kapi_data=0x{kapi_data_off:X}, total={total})")

if __name__ == '__main__':
    main()
