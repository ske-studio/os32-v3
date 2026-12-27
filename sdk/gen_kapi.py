import argparse
import os
import json
import re
import sys
from kapi_abi_x86 import fixed_arg_bytes
from pathlib import Path
# Keep mtimes of unchanged outputs: make's grouped target and the freshness
# checks (tools/check_artifacts.py) must not see regenerated-but-identical files
# as newer than the kernel image.
def _write_text_if_changed(self, data, encoding=None, errors=None, newline=None):
    try:
        if self.read_text(encoding=encoding or 'utf-8') == data:
            return len(data)
    except (FileNotFoundError, UnicodeDecodeError):
        pass
    return _orig_write_text(self, data, encoding=encoding, errors=errors, newline=newline)
_orig_write_text = Path.write_text
Path.write_text = _write_text_if_changed


parser = argparse.ArgumentParser(
    description="Generate KAPI files from sdk/kapi.json.", allow_abbrev=False)
parser.add_argument("--check", "--check-only", dest="check_only", action="store_true",
                    help="validate KAPI declarations without writing generated files")
parser.add_argument("--target", default="x86-pc98")
parser.add_argument("--feature-link", type=int, choices=(0, 1), default=0)
parser.add_argument("--feature-fep", type=int, choices=(0, 1), default=0)
parser.add_argument("--feature-ide", type=int, choices=(0, 1), default=0)
parser.add_argument("--out-dir", help="root directory for generated files")
parser.add_argument("json", nargs="?", default="sdk/kapi.json",
                    help="KAPI JSON input (default: sdk/kapi.json)")
args = parser.parse_args()
CHECK_ONLY = args.check_only
JSON_PATH = args.json
with open(JSON_PATH, "r", encoding="utf-8") as f:
    data = json.load(f)

def get_arg_names(args):
    names = []
    for a in args:
        if a == "...":
            names.append("...")
            continue
        m = re.search(r'([a-zA-Z0-9_]+)(\[[0-9]*\])?$', a)
        if m:
            names.append(m.group(1))
        else:
            names.append(a)
    return names


# ======================================================================== #
#  出力ポインタの書き込み可検査 (票 docs/tasks/memory/TASK_KAPI_OUTPUT_GUARD)
#
#  OS32 は CR0.WP = 0 で走るので、CPL=0 の wrapper は CPL=3 が渡した
#  **読み取り専用の USER ページ** (共有ライブラリの .text/.rodata、全アプリで
#  同じ物理) にも #PF なしで書けてしまう。ディスパッチャの早期検査
#  (kapi_argptr → ring3_ptr_ok) は「帯の中か」しか見ない。
#
#  そこで kapi.json の各エントリに `out` を書き、**target を呼ぶ前**に
#  出力範囲が present + RW + USER であることを確かめる wrapper を生成する。
#
#    "out": [{"arg": "buf",  "len": "size"}]            長さ引数つき
#           [{"arg": "info", "size": 40}]               固定長 (int か C 式)
#           [{"arg": "buf",  "len": "count", "unit": 512}]  個数 × 単位
#    "out": "none"    非 const ポインタが**入力**か関数ポインタ (書かない)
#    "out": "target"  target / body 自身が ring3_user_ranges_writable で
#                     検査している (kapi_sys_time_now / kapi_pci_bind_info)。
#                     ここで二重に見ると CR3 の往復が 2 倍になる。
#
#  **非 const のポインタ引数を持つのに `out` が無いエントリは生成エラー**
#  (check-kapi-out)。足したときに書き忘れると穴が開くため。
# ======================================================================== #

def _arg_decl_map(args):
    """引数名 → 宣言文字列 (可変長は除く)"""
    m = {}
    for a in args:
        if a == "...":
            continue
        m[get_arg_names([a])[0]] = a
    return m


def _is_out_ptr(decl):
    """非 const のポインタ引数か (= 書かれ得る引数)"""
    return ("*" in decl) and ("const" not in decl)


def _len_is_signed(decl):
    """長さ引数が符号つきか。負の長さは 0 に丸めて検査を飛ばす
    (既存の KAPI ごとの「長さ <= 0 のときの扱い」を変えないため)。"""
    d = decl.replace("*", " ")
    if re.search(r"\b(u8|u16|u32|u64|unsigned|size_t)\b", d):
        return False
    return True


def out_errors(api):
    """1 エントリ分の `out` の検査。エラー文字列の配列を返す。"""
    errs = []
    name = api.get("name", "?")
    args = api.get("args", []) or []
    decls = _arg_decl_map(args)
    outs = [n for n, d in decls.items() if _is_out_ptr(d)]
    spec = api.get("out", None)

    if spec is None:
        if outs:
            errs.append(
                "%s: 非 const のポインタ引数 %s があるのに \"out\" が無い。"
                "出力なら [{\"arg\":\"%s\",\"size\":N}] / [{\"arg\":\"%s\","
                "\"len\":\"<長さ引数>\"}]、書かないなら \"none\" を書く "
                "(票 TASK_KAPI_OUTPUT_GUARD)" % (name, ",".join(outs), outs[0], outs[0]))
        return errs

    if spec in ("none", "target"):
        if not outs:
            errs.append("%s: 非 const のポインタ引数が無いのに \"out\": \"%s\" がある"
                        % (name, spec))
        return errs

    if not isinstance(spec, list) or not spec:
        errs.append("%s: \"out\" は非空の配列か \"none\" / \"target\"" % name)
        return errs

    if not outs:
        errs.append("%s: 非 const のポインタ引数が無いのに \"out\" の範囲がある" % name)

    if api.get("direct", False):
        errs.append("%s: \"direct\" のエントリには wrapper が無いので範囲を検査できない "
                    "(\"none\" / \"target\" のみ)" % name)

    seen = []
    for r in spec:
        if not isinstance(r, dict) or "arg" not in r:
            errs.append("%s: \"out\" の要素は {\"arg\": ...} の辞書" % name)
            continue
        a = r["arg"]
        if a not in decls:
            errs.append("%s: \"out\" の arg \"%s\" は引数に無い" % (name, a))
            continue
        if not _is_out_ptr(decls[a]):
            errs.append("%s: \"out\" の arg \"%s\" は非 const のポインタではない (%s)"
                        % (name, a, decls[a]))
        if a in seen:
            errs.append("%s: \"out\" の arg \"%s\" が重複している" % (name, a))
        seen.append(a)
        has_len = "len" in r
        has_size = "size" in r
        if has_len == has_size:
            errs.append("%s/%s: \"len\" か \"size\" のどちらか一方を書く" % (name, a))
        if has_len:
            if r["len"] not in decls:
                errs.append("%s/%s: \"len\" の \"%s\" は引数に無い" % (name, a, r["len"]))
            elif _is_out_ptr(decls[r["len"]]) or "*" in decls[r["len"]]:
                errs.append("%s/%s: \"len\" の \"%s\" はポインタ" % (name, a, r["len"]))
            if "unit" in r:
                u = r["unit"]
                if isinstance(u, bool) or not (isinstance(u, int) or isinstance(u, str)):
                    errs.append("%s/%s: \"unit\" は正の整数か C の式の文字列" % (name, a))
                elif isinstance(u, int) and u <= 0:
                    errs.append("%s/%s: \"unit\" は正の整数" % (name, a))
                elif isinstance(u, str) and not u.strip():
                    errs.append("%s/%s: \"unit\" の式が空" % (name, a))
        if has_size:
            if "unit" in r:
                errs.append("%s/%s: \"unit\" は \"len\" と組で使う" % (name, a))
            s = r["size"]
            if isinstance(s, bool) or not (isinstance(s, int) or isinstance(s, str)):
                errs.append("%s/%s: \"size\" は正の整数か C の式の文字列" % (name, a))
            elif isinstance(s, int) and s <= 0:
                errs.append("%s/%s: \"size\" は正の整数" % (name, a))
            elif isinstance(s, str) and not s.strip():
                errs.append("%s/%s: \"size\" の式が空" % (name, a))

    for a in outs:
        if a not in seen:
            errs.append("%s: 非 const のポインタ引数 \"%s\" が \"out\" に無い "
                        "(出力でないなら \"out\": \"none\"、target が検査するなら "
                        "\"target\")" % (name, a))
    return errs


def input_errors(api):
    """`in` is wrapper-only range metadata; it never changes ABI declarations."""
    spec = api.get("in")
    if spec is None:
        return []
    if not isinstance(spec, list) or not spec:
        return [api["name"] + ': "in" must be a nonempty range list']
    decls = _arg_decl_map(api.get("args", []))
    errors = []
    seen = set()
    for r in spec:
        if not isinstance(r, dict) or r.get("arg") not in decls:
            errors.append(api["name"] + ': invalid "in" argument')
            continue
        if set(r) - {"arg", "len", "size", "unit", "target"} or ("target" in r and r["target"] is not True):
            errors.append(api["name"] + ": invalid input range keys")
        arg = r["arg"]
        if "*" not in decls[arg] or arg in seen:
            errors.append(api["name"] + ': invalid/duplicate "in" pointer ' + arg)
        seen.add(arg)
        if r.get("target") is True:
            if not (api.get("body") or api.get("target")):
                errors.append(api["name"] + ': target range needs a body or target')
            if set(r) == {"arg", "target"}:
                continue
        # Reuse the same size/len/unit validation without requiring other inputs.
        check = dict(api, args=[d.replace("const ", "") if n == arg else
                               d.replace("*", "*const ") if "*" in d else d
                               for n, d in decls.items()], out=[r])
        errors.extend(out_errors(check))
    if api.get("direct"):
        errors.append(api["name"] + ': "in" requires a wrapper')
    return errors


def guarded_args(api):
    """Length-aware guards must see NULL themselves (including zero length)."""
    names = set()
    for field in ("out", "in"):
        spec = api.get(field)
        if isinstance(spec, list):
            names.update(r["arg"] for r in spec)
    if api.get("out") == "target":
        names.update(n for n, d in _arg_decl_map(api.get("args", [])).items()
                     if _is_out_ptr(d))
    return names


def check_all_out(data):
    errs = []
    for api in data.get("api", []):
        errs.extend(out_errors(api))
        errs.extend(input_errors(api))
    return errs


def out_ranges_c(api, field="out"):
    """wrapper の先頭に出す (addr, len) の C 式の配列。無ければ空。"""
    spec = api.get(field, None)
    if not isinstance(spec, list):
        return []
    decls = _arg_decl_map(api.get("args", []) or [])
    ranges = []
    for r in spec:
        if r.get("target") is True:
            continue
        a = r["arg"]
        if "size" in r:
            s = r["size"]
            sz = ("%uu" % s) if isinstance(s, int) else str(s)
            ln = "KAPI_OUT_LEN(%s, %s)" % (a, sz)
        else:
            ln_arg = r["len"]
            if _len_is_signed(decls[ln_arg]):
                ln = "KAPI_OUT_LEN_S(%s, %s)" % (a, ln_arg)
            else:
                ln = "KAPI_OUT_LEN(%s, %s)" % (a, ln_arg)
            if "unit" in r:
                u = r["unit"]
                ustr = ("%uu" % u) if isinstance(u, int) else "(u32)(%s)" % u
                ln = "kapi_out_mul(%s, %s)" % (ln, ustr)
        ranges.append(("(u32)%s" % a, ln))
    return ranges


_out_errs = check_all_out(data)
if _out_errs:
    sys.stderr.write("ERROR: sdk/kapi.json の \"out\" 記述 (票 TASK_KAPI_OUTPUT_GUARD):\n")
    for e in _out_errs:
        sys.stderr.write("  - %s\n" % e)
    sys.stderr.write("  → %d 件。docs/KAPI_SPEC.md §3-3 を読む。\n" % len(_out_errs))
    sys.exit(1)

# ======================================================================== #
#  関数表の容量とデータ欄の固定配置 (票 TASK_KAPI_DATA_FIELDS、KAPI v63)
#
#  v62 まではデータ欄 (sbrk_heap_limit / shm_base) を関数表の直後に置いて
#  いたので、関数を 1 つ足すたびにオフセットが 4 バイト動き、旧バイナリが
#  黙って別の値を読んでいた。v63 から関数表の容量を `func_capacity` (R) で
#  予約した。v117 からデータ欄を関数表の前に置き、容量を増やしても動かさない。
# ======================================================================== #

def layout_errors(data):
    """容量と配置の検査。エラー文字列の配列を返す。"""
    errs = []
    n = len(data.get("api", []))
    cap = data.get("func_capacity", None)
    if cap is None:
        errs.append("\"func_capacity\" が無い (関数表の容量 R)")
        return errs
    if isinstance(cap, bool) or not isinstance(cap, int) or cap <= 0:
        errs.append("\"func_capacity\" は正の整数 (いま %r)" % (cap,))
        return errs
    if n > cap:
        errs.append("関数が %d 本あり、容量 func_capacity=%d を超えた。"
                    "次の R を決める票を起こす"
                    " (docs/ROADMAP.md の目安)" % (n, cap))
    sym = data.get("crt_kapi_symbol", None)
    if not isinstance(sym, str) or not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", sym or ""):
        errs.append("\"crt_kapi_symbol\" は C の識別子 (crt の大域変数 kapi の実名)")
    return errs


_layout_errs = layout_errors(data)
if _layout_errs:
    sys.stderr.write("ERROR: sdk/kapi.json の関数表の容量 (票 TASK_KAPI_DATA_FIELDS):\n")
    for e in _layout_errs:
        sys.stderr.write("  - %s\n" % e)
    sys.exit(1)

FUNC_COUNT = len(data["api"])
FUNC_CAPACITY = data["func_capacity"]
RESERVED = FUNC_CAPACITY - FUNC_COUNT
DATA_FIELDS_OFF = 8
FN_TABLE_FIRST = 2 + len(data["data_fields"])

from kapi_target_ppc import ABSENT_PROVIDER_SLOTS, ZERO_SLOTS
api_names = {fn["name"] for fn in data["api"]}
layout = json.loads(Path("tools/hwdev_layout.json").read_text())["types"]["KernelAPI"]
non_functions = {"magic", "version", "kapi_reserved"} | {f["name"] for f in data["data_fields"]}
for source, names in (("kapi_target_ppc.py", ABSENT_PROVIDER_SLOTS | ZERO_SLOTS),
                      ("hwdev_layout.json", set(layout) - non_functions)):
    missing = names - api_names
    if missing:
        sys.exit(f"{source}: unknown KernelAPI names: {', '.join(sorted(missing))}")

CRT_KAPI_SYMBOL = data["crt_kapi_symbol"]
LAYOUT_SECTION = ".os32_kapi_layout"

# Validate logical kinds before writing any output, including --check.
try:
    from target_profile import require
    profile = require(args.target, 'sdk')
    KAPI_PROVIDERS = {'x86-pc98': 'pc98', 'ppc-powermac': 'powermac'}
    provider = KAPI_PROVIDERS.get(args.target)
    if provider is None:
        raise ValueError('unsupported KAPI provider ' + args.target)
    powermac = provider == 'powermac'
    abi = profile['call_abi']
    if args.target != 'x86-pc98' and not args.out_dir:
        raise ValueError('non-x86 target requires --out-dir')
    for api in data['api']:
        fixed_arg_bytes(api.get('args', []))
        result = api.get('ret', 'void')
        if result != 'void':
            fixed_arg_bytes([result + ' result'])
except ValueError as error:
    sys.stderr.write('ERROR: ' + str(error) + '\n')
    sys.exit(1)

KAPI_PORTS = {}
if powermac:
    KAPI_PORTS = {
        "sys_halt": ("arch_exec_kapi.h", "(void)arch_kapi_wait_once()"),
        "tvram_clear": ("platform_console.h", "platform_console_clear()"),
    }
    from kapi_target_ppc import PROVIDER_EXTERNS, absent_providers, absent_result
    ABSENT_PROVIDER_SLOTS, ABSENT_PROVIDER_INCLUDES = absent_providers(
        link=args.feature_link, ide=args.feature_ide)

if CHECK_ONLY:
    print("check-kapi-out: %s の \"out\" 記述 OK (%d エントリ)"
          % (JSON_PATH, len(data.get("api", []))))
    sys.exit(0)

# The input is read before changing directory. Target output trees are isolated;
# architecture-specific adapters and bindings are supplied by later stages.
if args.out_dir:
    Path(args.out_dir).mkdir(parents=True, exist_ok=True)
    os.chdir(args.out_dir)
    for directory in ('sys/include', 'sdk/include/os32', 'sys/kapi', 'sys/kern/exec'):
        Path(directory).mkdir(parents=True, exist_ok=True)

# Internal logical metadata; public declarations and argsize stay byte identical.
fixed_args = [[a for a in api.get('args', []) if a != '...'] for api in data['api']]
fixed_max = max(map(len, fixed_args), default=0)
internal = ('/* AUTOGENERATED FILE - DO NOT EDIT */\n'
            '#ifndef OS32_KAPI_CALL_GENERATED_H\n#define OS32_KAPI_CALL_GENERATED_H\n'
            '#include "types.h"\n'
            'enum kapi_value_kind { KAPI_VALUE_INTEGER, KAPI_VALUE_POINTER };\n'
            f'#define KAPI_FIXED_MAX {fixed_max}u\n'
            'static const u8 kapi_fixed_count[] = {\n')
internal += ''.join(f'    {len(a)}, /* {api["name"]} */\n' for api, a in zip(data['api'], fixed_args))
internal += '};\nstatic const u8 kapi_fixed_kind[][KAPI_FIXED_MAX] = {\n'
for api, declarations in zip(data['api'], fixed_args):
    kinds = ['KAPI_VALUE_POINTER' if '*' in a else 'KAPI_VALUE_INTEGER' for a in declarations]
    internal += '    { ' + (', '.join(kinds) or '0') + ' }, /* ' + api['name'] + ' */\n'
internal += '};\n#endif\n'
os.makedirs('include', exist_ok=True)
Path('sys/include/kapi_call_generated.h').write_text(internal, encoding='utf-8')

# PPC invokes the typed KernelAPI fields from logical 32-bit values.  The
# variadic slot has no syscall ABI; future unsupported signatures are rejected
# by the logical-kind validation above before any output is written.
if abi == "powerpc-sysv":
    adapter = ("/* AUTOGENERATED FILE - DO NOT EDIT */\n"
               "/* Include after KernelAPI and struct kapi_values are defined. */\n"
               "static u32 ppc_kapi_invoke(KernelAPI *api, unsigned slot,\n"
               "                           const struct kapi_values *values)\n{\n"
               "    switch (slot) {\n")
    for slot, api in enumerate(data["api"]):
        declarations = api.get("args", [])
        if "..." in declarations or len(declarations) > 8:
            continue
        arguments = []
        for index, declaration in enumerate(declarations):
            name = get_arg_names([declaration])[0]
            kind = declaration[:declaration.rfind(name)].strip()
            arguments.append(f"({kind})values->value[{index}]")
        call = f"api->{api['name']}({', '.join(arguments)})"
        adapter += f"    case {slot}:\n"
        if api["ret"] == "void":
            adapter += f"        {call};\n        return 0;\n"
        else:
            adapter += f"        return (u32){call};\n"
    adapter += "    default:\n        return (u32)OS32_ERR_NOSYS;\n    }\n}\n"
    Path("sys/include/ppc_kapi_adapter_generated.h").write_text(adapter, encoding="utf-8")

# --- HEADER (os32_kapi_generated.h) ---
header_content = """/* AUTOGENERATED FILE - DO NOT EDIT */
#ifndef OS32_KAPI_GENERATED_H
#define OS32_KAPI_GENERATED_H

typedef struct {
    u32 magic;
    u32 version;
"""
for field in data.get("data_fields", []):
    comment = field.get("comment", "")
    if comment:
        header_content += f"    {field['type']} {field['name']};  /* {comment} */\n"
    else:
        header_content += f"    {field['type']} {field['name']};\n"

for api in data["api"]:
    ret = api["ret"]
    name = api["name"]
    args = ", ".join(api["args"]) if api.get("args") else "void"
    header_content += f"    {ret} (__cdecl *{name})({args});\n"

# 実表の予約口は 0。ユーザー表の各スタブは dispatch の範囲検査を通る。
if RESERVED > 0:
    header_content += (f"    /* 予約 (KAPI_FUNC_COUNT..KAPI_FUNC_CAPACITY-1、{RESERVED} 本)。"
                       "末尾追記はここを削って使う */\n")
    header_content += f"    i32 (__cdecl *kapi_reserved[{RESERVED}])(void);\n"

header_content += "} KernelAPI;\n\n"

# --- M2 (KAPI トランポリン): CONTRACTS C5 ---
# KAPI_FUNC_COUNT = 関数スロット数 (トランポリンのスタブ生成ループ / int 0x80
# ディスパッチャの範囲チェックに使う)。データフィールドは含めない。
header_content += f"#define KAPI_FUNC_COUNT {len(data['api'])}\n"
# 関数表の容量 (予約込みのスロット数)。トランポリンのスタブはこの本数ぶん置く。
header_content += f"#define KAPI_FUNC_CAPACITY {FUNC_CAPACITY}\n"
header_content += f"#define KAPI_FUNC_RESERVED {RESERVED}\n"
# データ欄の先頭オフセット (固定、票 TASK_KAPI_DATA_FIELDS)。OS32X ヘッダ v3 の
# kapi_data_off と一致しなければ exec / shlib ローダが断る。
header_content += f"#define KAPI_DATA_FIELDS_OFF 0x{DATA_FIELDS_OFF:X}\n"
for _i, _field in enumerate(data.get("data_fields", [])):
    # u32 単位の添字 (トランポリンの表 tbl[] を書くときに使う)
    header_content += (f"#define KAPI_DATA_IDX_{_field['name'].upper()} "
                       f"{DATA_FIELDS_OFF // 4 + _i}\n")
header_content += f"#define OS32_KAPI_LAYOUT_SECTION \"{LAYOUT_SECTION}\"\n"
header_content += """
/* 配置の刻印 (票 TASK_KAPI_DATA_FIELDS、ヘッダ v3)。ELF の非ロードの
 * セクション .os32_kapi_layout に KAPI_DATA_FIELDS_OFF を 1 語置く。
 * mkos32x.py / mkshlib.py がそれを読んで OS32X ヘッダ v3 の kapi_data_off に
 * 写す (刻印が無ければ生成を断る)。置くのは crt0 (sdk/crt/crt0_c.c) の 1 か所
 * と、crt0 を使わない試験バイナリ・Rust の os32api。ファイルスコープに
 * `OS32_KAPI_LAYOUT_STAMP();` と書く。フラグ "" = 非 alloc なので平らな
 * バイナリには入らない。 */
"""
STAMP_DEFINE = ("#define OS32_KAPI_LAYOUT_STAMP() __asm__(\".pushsection "
                f"{LAYOUT_SECTION},\\\"\\\",@progbits\\n\\t.p2align 2\\n"
                f"\\t.long 0x{DATA_FIELDS_OFF:X}\\n\\t.popsection\")\n")
header_content += STAMP_DEFINE
header_content += f"""
/* 作り直し忘れの検出 (ユーザー決裁 2026-09-24)。crt の大域変数 `kapi` の
 * 実名を {CRT_KAPI_SYMBOL} にする。v62 以前にコンパイルしたオブジェクトは
 * `kapi` を参照したままなので、新しい crt とリンクすると未定義参照で落ちる。
 * カーネル (__KERNEL_BUILD__) は自前の kapi を持つので対象外。 */
#ifndef __KERNEL_BUILD__
#define OS32_KAPI_CRT_SYMBOL {CRT_KAPI_SYMBOL}
#define kapi {CRT_KAPI_SYMBOL}
#endif
"""
# kapi_argsize[slot] = 各スロットの cdecl 引数バイト数 (固定分)。i386 では
# int/ポインタ/char/short いずれも 4B スタックスロット。可変長 (...) は
# 固定分のみを数える (ディスパッチャが下限に使う)。カーネル側 (kapi_generated.c)
# で定義。プログラム側では未使用。
header_content += "extern const u16 kapi_argsize[KAPI_FUNC_COUNT];\n"
# kapi_argptr[slot] = 固定引数のうちポインタ型のビットマスク (bit k = 引数 k が
# ポインタ)。int 0x80 ディスパッチャが wrap 呼び出し前に 0x400000帯/SHM/VRAM
# 範囲を早期検証するのに使う (可変長 ... はガードで担保)。カーネル側で定義。
header_content += "extern const u16 kapi_argptr[KAPI_FUNC_COUNT];\n"

header_content += "\n#endif\n"

Path("sdk/include/os32/os32_kapi_generated.h").write_text(header_content, encoding='utf-8')

# --- SLOTS HEADER (os32_kapi_slots.h) ---
# int 0x80 のスロット番号を名前で引くための定数。型やプロトタイプに依存しない
# 単独のヘッダにしておく: crt0/KAPI 非依存の自己完結テスト (userland/tests/
# ring3_guard.c 等) が `int 0x80` を直に発行するとき、直値 (84 = sys_exit) を
# 書かずに済むようにするため (レビュー #7 の nit、2026-09-06)。KAPI は末尾追記
# のみなので番号は変わらないが、名前で書く方が読める。
slots_content = """/* AUTOGENERATED FILE - DO NOT EDIT (sdk/gen_kapi.py, from sdk/kapi.json) */
/* int 0x80 のスロット番号 (KernelAPI 関数表の index、CONTRACTS C5)。      */
/* 型に依存しないので、どのソースからも単独で include できる。             */
#ifndef OS32_KAPI_SLOTS_H
#define OS32_KAPI_SLOTS_H

"""
for i, api in enumerate(data["api"]):
    slots_content += f"#define KAPI_SLOT_{api['name'].upper()} {i}\n"
slots_content += f"\n#define KAPI_SLOT_COUNT {len(data['api'])}\n"
# crt0 を使わない試験バイナリ (ring3_hello 等) はこのヘッダだけを引くので、
# 配置の刻印もここに出す (os32_kapi_generated.h と同じ字面 = 再定義しても可)。
slots_content += f"#define KAPI_FN_TABLE_FIRST {FN_TABLE_FIRST}\n"
slots_content += f"#define KAPI_FUNC_CAPACITY {FUNC_CAPACITY}\n"
slots_content += f"#define KAPI_DATA_FIELDS_OFF 0x{DATA_FIELDS_OFF:X}\n"
slots_content += STAMP_DEFINE
slots_content += "\n#endif\n"

Path("sdk/include/os32/os32_kapi_slots.h").write_text(slots_content, encoding='utf-8')


# --- C FILE (kapi_generated.c) ---
c_content = "/* AUTOGENERATED FILE - DO NOT EDIT */\n#include \"os32_kapi_shared.h\"\n"
for header in dict.fromkeys(header for header, _ in KAPI_PORTS.values()):
    c_content += f'#include "{header}"\n'
for inc in data.get("includes", []):
    if powermac and inc in ABSENT_PROVIDER_INCLUDES:
        continue
    c_content += f"#include \"{inc}\"\n"

c_content += "\n"
for ext in data.get("externs", []):
    if powermac and ext not in PROVIDER_EXTERNS:
        continue
    c_content += f"{ext}\n"
c_content += "\n"

# 計測ビルド (-DKAPI_PROFILE) 用のカウンタ。既定では KAPI_HIT が空になる。
# slot 番号は api 配列の並び順 = KernelAPI 表の並び順 (exec_kapi_init.inc と同じ)。
c_content += '#include "kapi_profile.h"\n\n'
c_content += "#ifdef KAPI_PROFILE\n"
c_content += f"volatile u32 kapi_hits[{len(data['api'])}];\n"
c_content += "#endif\n\n"

# --- M2: kapi_argsize[] (CONTRACTS C5) ---
# slot = api 配列の並び順 (KernelAPI 表 / wrap / init と同一)。
c_content += "/* 各スロットの cdecl 引数バイト数 (固定分)。int 0x80 ディスパッチャが\n"
c_content += " * ユーザスタックからこの量をコピーして本物の wrap を呼ぶ (可変長は下限)。 */\n"
c_content += "const u16 kapi_argsize[KAPI_FUNC_COUNT] = {\n"
for _slot, _api in enumerate(data["api"]):
    _bytes = fixed_arg_bytes(_api.get("args", []))
    _variadic = any(a == "..." for a in _api.get("args", []))
    _tag = "  /* %s%s */" % (_api["name"], " (...)" if _variadic else "")
    c_content += f"    {_bytes},{_tag}\n"
c_content += "};\n\n"

# --- M2e: kapi_argptr[] (CONTRACTS C5 追記) ---
c_content += "/* 各スロットの固定引数のうち早期検査するポインタのビットマスク (bit k = 引数 k)。\n"
c_content += " * 長さ付き引数は wrap の全域検査へ委ねる (NULL・長さ0を許可)。 */\n"
c_content += "const u16 kapi_argptr[KAPI_FUNC_COUNT] = {\n"
for _slot, _api in enumerate(data["api"]):
    _mask = 0
    _k = 0
    for _a in _api.get("args", []):
        if _a == "...":
            continue
        if "retired" not in _api and "*" in _a and get_arg_names([_a])[0] not in guarded_args(_api):
            _mask |= (1 << _k)
        _k += 1
    _pnames = [get_arg_names([a])[0] for a in _api.get("args", []) if a != "..." and "*" in a]
    _tag = ("  /* %s: %s */" % (_api["name"], ",".join(_pnames))) if _mask else ("  /* %s */" % _api["name"])
    c_content += f"    0x{_mask:04X},{_tag}\n"
c_content += "};\n\n"

# --- 出力ポインタの書き込み可検査 (票 TASK_KAPI_OUTPUT_GUARD) -------------
_all_ranges = [out_ranges_c(a, field) for a in data["api"] for field in ("out", "in")]
_needs_mul = any("kapi_out_mul(" in ln for rs in _all_ranges for (_p, ln) in rs)

c_content += "/* ---- 出力ポインタの書き込み可検査 (票 TASK_KAPI_OUTPUT_GUARD) --------\n"
c_content += " * OS32 は CR0.WP = 0 なので、CPL=0 の wrapper は CPL=3 が渡した\n"
c_content += " * 読み取り専用の USER ページ (共有ライブラリの .text/.rodata、全アプリで\n"
c_content += " * 同じ物理) にも #PF なしで書ける。ディスパッチャの早期検査\n"
c_content += " * (kapi_argptr → ring3_ptr_ok) は帯しか見ないので、**target を呼ぶ前**に\n"
c_content += " * ring3_user_ranges_writable で present + RW + USER を確かめる。\n"
c_content += " * 断ったら ring3_fault_kill() (戻らない)。CPL=0 の直呼びは素通し。\n"
c_content += " *\n"
c_content += " * 長さの決め方 (kapi.json の \"out\" から生成):\n"
c_content += " *   NULL + 非零長 → B1 で拒否。NULL + 長さ0 はアクセスしない\n"
c_content += " *   長さ 0 / 負   → 見ない (target 側も書かないか、既存どおりの扱い)\n"
c_content += " *   個数 × 単位   → あふれたら 0xFFFFFFFF (= 必ず拒否) にする\n"
c_content += " * 1 回の呼び出しで 2 範囲まで見られるので、3 範囲以上は 2 本ずつに割る\n"
c_content += " * (**どれか 1 つでも不可なら 1 バイトも書かない**)。 */\n"
c_content += "#define KAPI_OUT_LEN(p, n)    ((u32)(n))\n"
c_content += "#define KAPI_OUT_LEN_S(p, n)  (((int)(n) > 0) ? (u32)(n) : 0u)\n"
if _needs_mul:
    c_content += "\nstatic u32 kapi_out_mul(u32 n, u32 unit)\n{\n"
    c_content += "    if (unit == 0) return 0u;\n"
    c_content += "    if (n > (0xFFFFFFFFUL / unit)) return 0xFFFFFFFFUL;  /* あふれ → 拒否 */\n"
    c_content += "    return n * unit;\n}\n"
c_content += "\n"


def out_guard_c(api):
    """wrapper 先頭に置く検査。C89 なので宣言の後、文の先頭に出る。"""
    ranges = out_ranges_c(api)
    if not ranges:
        return ""
    pairs = []
    i = 0
    while i < len(ranges):
        a = ranges[i]
        b = ranges[i + 1] if i + 1 < len(ranges) else ("(u32)0", "0u")
        pairs.append((a, b))
        i += 2
    calls = []
    for (a, b) in pairs:
        head = "!ring3_user_ranges_writable("
        one = "%s%s, %s,\n                                    %s, %s)" % (
            head, a[0], a[1], b[0], b[1])
        longest = max(len(x) for x in (a[0] + a[1], b[0] + b[1]))
        # 長い式は 1 行 1 引数にして桁を抑える
        if longest > 56:
            one = "%s\n            %s, %s,\n            %s, %s)" % (
                head, a[0], a[1], b[0], b[1])
        calls.append(one)
    text = "    /* 出力範囲が書けるか (票 TASK_KAPI_OUTPUT_GUARD) */\n"
    text += "    if (" + " ||\n        ".join(calls) + ") {\n"
    text += "        ring3_fault_kill();   /* 戻らない */\n    }\n"
    return text


def input_guard_c(api):
    ranges = out_ranges_c(api, "in")
    if not ranges:
        return ""
    # ring3_user_range_ok rejects NULL even for len=0; skip the empty range.
    calls = ["!kapi_in_range(%s, %s)" % (p, n) for p, n in ranges]
    return ("    /* 入力の全範囲を B1 で検査 (USER/read)。 */\n"
            "    if (" + " ||\n        ".join(calls) + ") {\n"
            "        ring3_fault_kill();\n    }\n")

c_content += "static int kapi_in_range(u32 p, u32 len)\n{\n"
c_content += "    return !len || ring3_user_range_ok(p, len);\n}\n\n"


def argument_guard_c(api):
    text = ""
    if "invalid_length" in api:
        text += f'    if ({api["invalid_length"]}) return OS32_ERR_INVAL;\n'
    return text + out_guard_c(api) + input_guard_c(api)


# Legacy dispatch may consume a session call before its ordinary wrapper.
c_content += "int kapi_v86s_check(u32 slot, const u32 *words)\n{\n    switch (slot) {\n"
for slot, api in enumerate(data["api"]):
    if not api["name"].startswith("v86s_"):
        continue
    guard = argument_guard_c(api)
    if not guard:
        continue
    c_content += f"    case {slot}: {{ /* {api['name']} */\n"
    for index, (arg, decl) in enumerate(_arg_decl_map(api["args"]).items()):
        if re.search(r"\b" + arg + r"\b", guard):
            arg_type = decl[:-len(arg)].strip()
            c_content += f"        {decl} = ({arg_type})words[{index}];\n"
    c_content += "".join("    " + line for line in guard.splitlines(True))
    c_content += "        break;\n    }\n"
c_content += "    }\n    return 0;\n}\n\n"


# 予約スロットの「未実装」(CPL=0 の呼び手向け。CPL=3 はトランポリンの
# スタブ → ディスパッチャが slot >= KAPI_FUNC_COUNT で kill)。
c_content += "/* 予約スロット (KAPI_FUNC_COUNT..KAPI_FUNC_CAPACITY-1) の中身。\n"
c_content += " * CPL=0 の呼び手 (常駐シェル・--cpl0) は NULL ではなくここへ来る。 */\n"

for slot, api in enumerate(data["api"]):
    if api.get("direct", False):
        continue

    ret = api["ret"]
    name = api["name"]
    args_str = ", ".join(api.get("args", []))
    if not args_str: args_str = "void"

    c_content += f"{ret} __cdecl wrap_{name}({args_str})\n{{\n"
    if "retired" in api:
        for arg in get_arg_names(api.get("args", [])):
            c_content += f"    (void){arg};\n"
        result = api["retired"]["result"]
        if result is not None:
            c_content += f"    return {result};\n"
        c_content += "}\n\n"
        continue
    # sys_yield stays on the common exec_sys_yield: it parks an exec_start child
    # (arch-ctx-guest lifecycle) and runs idle_work itself.
    if name in KAPI_PORTS:
        _, call = KAPI_PORTS[name]
        c_content += f"    {call};\n}}\n\n"
        continue
    absent = powermac and name in ABSENT_PROVIDER_SLOTS
    optional_loop = powermac and name in ("loop_attach", "loop_detach", "loop_status")
    if optional_loop:
        c_content += "#if defined(OS32_FEATURE_LOOP) && !OS32_FEATURE_LOOP\n"
        for arg in get_arg_names(api.get("args", [])):
            c_content += f"    (void){arg};\n"
        if ret != "void":
            c_content += f"    return ({ret}){absent_result(api)};\n"
        c_content += "#else\n"
    optional_db = powermac and name.startswith("db_")
    if optional_db:
        c_content += "#if defined(OS32_HOOK_KAPI_DB) && !OS32_HOOK_KAPI_DB\n"
        for arg in get_arg_names(api.get("args", [])):
            c_content += f"    (void){arg};\n"
        result = "0" if name == "db_mem_used" else absent_result(api)
        c_content += f"    return ({ret}){result};\n#else\n"
    c_content += f"    KAPI_HIT({slot});\n"
    c_content += argument_guard_c(api)

    if absent:
        for arg in get_arg_names(api.get("args", [])):
            c_content += f"    (void){arg};\n"
        if ret != "void":
            c_content += f"    return ({ret}){absent_result(api)};\n"
        c_content += "}\n\n"
        continue
    if "body" in api:
        lines = api["body"].split("\n")
        for line in lines:
            c_content += f"    {line}\n"
    else:
        target = api.get("target", name)
        arg_names = get_arg_names(api.get("args", []))
        args_call = ", ".join(arg_names)
        
        if ret == "void":
            c_content += f"    {target}({args_call});\n"
        else:
            c_content += f"    return {target}({args_call});\n"
            
    if optional_db or optional_loop:
        c_content += "#endif\n"
    c_content += "}\n\n"

Path("sys/kapi/kapi_generated.c").write_text(c_content, encoding='utf-8')

# --- INC FILE (exec_kapi_init.inc) ---
inc_content = "/* AUTOGENERATED FILE - DO NOT EDIT */\n"

for api in data["api"]:
    if not api.get("direct", False):
        ret = api["ret"]
        name = api["name"]
        args_str = ", ".join(api.get("args", []))
        if not args_str: args_str = "void"
        inc_content += f"extern {ret} __cdecl wrap_{name}({args_str});\n"

inc_content += "\nkapi->magic = 0x4B415049UL;\n"
inc_content += f"kapi->version = {data['version']};\n\n"

for api in data["api"]:
    name = api["name"]
    if api.get("direct", False):
        target = api.get("target", name)
        inc_content += f"    kapi->{name} = (void *){target};\n"
    else:
        inc_content += f"    kapi->{name} = wrap_{name};\n"

if RESERVED > 0:
    inc_content += "    {\n        u32 _kr;\n"
    inc_content += "        for (_kr = 0; _kr < (u32)KAPI_FUNC_RESERVED; _kr++)\n"

    inc_content += "            kapi->kapi_reserved[_kr] = 0;\n    }\n"

# データフィールド初期化 (デフォルトは0、exec_run等で動的にセットされる)
for field in data.get("data_fields", []):
    inc_content += f"    kapi->{field['name']} = 0;\n"

Path("sys/kern/exec/exec_kapi_init.inc").write_text(inc_content, encoding='utf-8')
    
print("SSOT: Successfully generated kapi files.")

# D35: independent generations, shared with P7. Values live only in kapi.json.
g = data["generations"]
names = {"os32x_format": "OS32X_HDR_VERSION", "kapi_abi": "OS32_KAPI_ABI_GENERATION",
         "memory_layout": "OS32_MEMORY_LAYOUT_GENERATION", "shlib_protocol": "OS32_SHLIB_PROTOCOL"}
for key in names:
    if type(g.get(key)) is not int or not 0 < g[key] <= 0xffffffff:
        raise SystemExit("invalid generation: " + key)
values = {names[k]: g[k] for k in names}
values["OS32X_MIN_API"] = data.get("min_api", data["version"])
from pathlib import Path

for directory in ("sdk/include/os32", "sdk/rust/os32api/src", "sdk/crt", "sdk/link"):
    Path(directory).mkdir(parents=True, exist_ok=True)
Path("sdk/include/os32/os32_generations.h").write_text(
    "/* AUTOGENERATED from sdk/kapi.json - DO NOT EDIT */\n#ifndef OS32_GENERATIONS_H\n#define OS32_GENERATIONS_H\n" +
    "".join(f"#define {k} {v}UL\n" for k, v in values.items()) +
    r"""#define OS32_GENERATIONS_STAMP() \
    static const unsigned long os32_generations[] \
    __attribute__((section(".os32_generations"), used, aligned(4))) = { \
        OS32X_HDR_VERSION, OS32_KAPI_ABI_GENERATION, OS32_MEMORY_LAYOUT_GENERATION, OS32_SHLIB_PROTOCOL }
#endif
""")
Path("sdk/os32_generations.py").write_text("# AUTOGENERATED from sdk/kapi.json - DO NOT EDIT\n" +
    "".join(f"{k} = {v}\n" for k,v in values.items()) +
    f"KAPI_FN_TABLE_FIRST = {FN_TABLE_FIRST}\nKAPI_DATA_FIELDS_OFF = {DATA_FIELDS_OFF}\n")
Path("sdk/rust/os32api/src/generations.rs").write_text(
    "// AUTOGENERATED from sdk/kapi.json - DO NOT EDIT\n" +
    "".join(f"pub const {k}: u32 = {v};\n" for k,v in values.items()))
# Forced per-C-unit reference and note. Reference catches old SDK inputs at link.
tag = f"__os32_abi_{g['kapi_abi']}_mem_{g['memory_layout']}_fmt_{g['os32x_format']}"
record = [g['os32x_format'], g['kapi_abi'], g['memory_layout'], g['shlib_protocol']]
Path("sdk/include/os32/os32_unit_stamp.h").write_text(
    "/* AUTOGENERATED from sdk/kapi.json - DO NOT EDIT */\n" +
    f"extern const unsigned int {tag};\n" +
    "static const unsigned int os32_unit_note[] __attribute__((used,section(\".os32_generations\"))) = {" +
    ",".join(str(v) for v in record) + "};\n" +
    f"static const void *const os32_unit_ref __attribute__((used,section(\".os32_generation_ref\"))) = &{tag};\n")
Path("sdk/crt/generations.inc").write_text(
    "; AUTOGENERATED from sdk/kapi.json - DO NOT EDIT\nsection .os32_generations noalloc\n" +
    "dd " + ",".join(str(v) for v in record) + "\n" +
    f"extern {tag}\nsection .os32_generation_ref noalloc\ndd {tag}\n")
Path("sdk/link/generations.ld").write_text(
    "/* AUTOGENERATED from sdk/kapi.json - DO NOT EDIT */\n" + f"{tag} = 0;\n")

for filename in ("sdk/link/app.ld", "sdk/link/ppc/app.ld", "sdk/link/app_sys.ld", "sdk/link/ppc/app_sys.ld", "sdk/link/shlib.ld", "sdk/link/ppc/shlib.ld", "build/os32.ld"):
    path = Path(filename)
    if path.exists():
        text = path.read_text()
        text = re.sub(r"/\* GENERATED GENERATION REF BEGIN \*/.*?/\* GENERATED GENERATION REF END \*/",
                      f"/* GENERATED GENERATION REF BEGIN */\n{tag} = 0;\n/* GENERATED GENERATION REF END */", text, flags=re.S)
        path.write_text(text)
