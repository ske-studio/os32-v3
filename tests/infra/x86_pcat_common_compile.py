"""Compile common C against an empty second x86 machine. See docs/design/build/pcat.md."""
import ast
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from functools import cache
from hashlib import sha256
import json
import os
from pathlib import Path
import re
import shlex
import shutil
import subprocess
import sys
import tempfile

ROOT = Path.cwd()
sys.path.insert(0, str(ROOT))
from tests.support.product import TARGETS, product_target
from tests.support.media import Failure, main, make
from sdk.target_profile import PROFILES
from tests.support.tracked import paths
from tools.ownership import Inventory

OUT = ROOT / "build/out/x86-pcat"
PROOF = ROOT / "evidence/x86_pcat_common_compile/pcat"
CROSS = Path(os.environ.get("CROSS_DIR", "/usr/local/cross")).resolve()
ENV = dict(PATH=f"{CROSS}/bin:{os.environ['PATH']}", LC_ALL="C", CROSS_DIR=str(CROSS),
           TMPDIR=os.environ.get("TMPDIR", "/tmp"), PYTHONDONTWRITEBYTECODE="1")
ENV.update({k: os.environ[k] for k in ("OMAKE_OWNER", "OMAKE_HELD") if k in os.environ})
IMAGES = {"pc98": "pc98", "powermac": "powermac", "kboot-core": "core",
          "kboot-link": "link", "kboot-link-sh": "link-sh"}
FEATURES = "LINK EXEC USERSHELL USB PC98_PENDING LOOP IDE FEP SQLITE".split()
HOOKS = "gfx gfx_poll surface gui font_guard font_lease ime shlib legacy r1 reclaim kapi_db serial_diag".split()
KAPI = "sys/kapi/kapi_generated.c"
CRT = "sdk/crt/syscalls.c"
CRT_CHILD = "userland/lib/rt/ls.c"
CRT_TARGETS = ("sdk/crt/syscalls.o", "sdk/crt/resident/syscalls.o")
FEP = "sys/kern/ime/fep_module.c"
HW = "sys/platform/pcat/platform_hwb_addr.h"
GENERATED = ["sys/include/kapi_call_generated.h", "sys/kern/exec/exec_kapi_init.inc",
             *["sdk/include/os32/os32_" + n + ".h" for n in ("kapi_generated", "kapi_slots", "generations", "unit_stamp")]]
RESIDENT = "build/out/fep/fep_resident.h"
MESSAGES = re.findall(r"^OWN_GENERATED \+= (build/out/gen/i18n/msg_\w+\.h)\|",
                      Path("build/sources/ownership.mk").read_text(), re.M)
CPU = {"sys/arch/x86/x86_flags.h", "sys/arch/x86/kernel/gdt.h", "sys/arch/x86/kernel/tss.h"}


def check(ok, message):
    if not ok:
        raise Failure(message)


def save(path, data):
    path.write_text(json.dumps(data, ensure_ascii=False, sort_keys=True) + "\n")


def copy(root, dest, name):
    target = dest / name
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(root / name, target)


def inputs():
    names = paths(ROOT)
    if (ROOT / ".git").exists():
        names.update(subprocess.check_output(["git", "ls-files", "--others", "--exclude-standard"], text=True).splitlines())
    return sorted(n for n in names if (n in ("Makefile", "rust-toolchain.toml") or n.startswith(
        ("build/", "sys/", "sdk/", "tools/", "include/", "lib/", "userland/", "boot/", "assets/", ".cargo/", "docs/design/hwdev/")))
        and not n.startswith("build/out/") and not n.endswith((".o", ".d", ".pyc"))
        and Path(n).is_file() and Path(n).resolve() == ROOT / n)


def product(image, *args):
    arch, platform = product_target(IMAGES[image])
    if image == "pc98":
        args = ("--eval", "override INC_CPU = x86", "--eval", "override INC_MACHINE = pcat", *args)
    return subprocess.check_output(["make", "-j1", "CCACHE=", "ARCH="+arch, "PLATFORM="+platform,
                                    "IMAGE="+image, *args], cwd=OUT/image, env=ENV, text=True)


def query(image):
    keys = ["C_COMMON", "C_SELECTED", "C_COMMON_CORE", "C_COMMON_COMPILE_ONLY_PPC",
            "C_COMMON_PC98_PENDING", "C_COMMON_EXEC_HOOKS", "HOOK_DEFS", "EXEC_HOOKS",
            *["FEATURE_"+f for f in FEATURES]]
    if image == "pc98":
        keys += ["KERNEL_CFLAGS", "INC_KERNEL", "PROGRAM_FLAGS", "USER_CFLAGS",
                 "C_ARCH", "C_PLATFORM", "C_KERNEL"]
    result = query_lists(image, keys)
    check(set(result["EXEC_HOOKS"]) == set(HOOKS), "unknown product selection")
    return result


def query_lists(image, keys):
    rule = "probe-list: ; @" + " ".join(f"echo {key} $({key});" for key in keys)
    args = ["-s", "--eval", rule, "probe-list"]
    if image == "pcat":
        text = subprocess.check_output(
            ["make", "-f", "build/sources/order.mk", "-f", "build/sources/common.mk",
             "-f", "build/arch/x86-sources.mk", "ARCH=x86", "PLATFORM=pcat",
             "INC_CPU=x86", "INC_MACHINE=pcat", *args], cwd=OUT/"pc98", env=ENV, text=True)
    else:
        text = product(image, *args)
    result = {k: v for k, *v in map(str.split, text.splitlines())}
    check(result.keys() == set(keys), f"{image} selection keys: {result.keys() ^ set(keys)}")
    return result


def check_order(clocks):
    empty = ["C_PLATFORM", "C_FEATURES", "ASM_FEATURES", "C_ORDER_LEGACY",
             "ASM_ORDER_LEGACY", "C_ORDER_TAIL"]
    q = query_lists("pcat", ["C_COMMON_CORE", "C_ARCH", "ASM_ARCH", "C_KERNEL", "ASM_KERNEL",
                             "ASM_EXTRA_OBJ", "KERNEL_SRC_DIRS", *empty])
    for key in ("C_ARCH", "ASM_ARCH"):
        check(q[key], f"empty {key}")
    for key in empty:
        check(not q[key], f"unexpected {key}: {q[key]}")
    for key, expected in (("C_KERNEL", q["C_COMMON_CORE"] + q["C_ARCH"]), ("ASM_KERNEL", q["ASM_ARCH"])):
        check(q[key] == expected, f"{key}: {q[key]} != {expected}")
    for key in ("C_KERNEL", "ASM_KERNEL", "ASM_EXTRA_OBJ"):
        for src in q[key]:
            check(src not in clocks, f"時刻 2 語 in {key}: {src}")
            check("platform" not in Path(src).parts, f"platform input in {key}: {src}")
    for path in q["KERNEL_SRC_DIRS"]:
        check("pc98" not in Path(path).parts, f"pc98 in KERNEL_SRC_DIRS: {path}")


def recipes(text):
    target = None
    for line in text.splitlines():
        match = re.search(r": (?:update target|target) '([^']+)'", line)
        if match:
            target = match[1]
        if not line.startswith("i386-elf-gcc ") or " -c " not in line:
            continue
        args = shlex.split(line)[1:]
        sources = [a for a in args if a.endswith(".c")]
        if len(sources) != 1 or "-o" not in args:
            continue
        obj = args[args.index("-o")+1]
        if obj.startswith("boot/"):
            continue
        check(target, "unknown make target " + obj)
        yield (sources[0], obj), (target, args)


def expand():
    # Discover output names first. Expand the individual targets together in one
    # serial make to retain private flags and automatic variables for each rule.
    discovered = dict(recipes(product("pc98", "--trace", "-n", "kernel", "libs", "programs", *CRT_TARGETS)))
    targets = sorted({t for (src, obj), (t, args) in discovered.items()
                      if src.startswith(("sys/", "lib/", "userland/")) or obj in CRT_TARGETS})
    actual = dict(recipes(product("pc98", "--trace", "-n", *targets)))
    result = defaultdict(list)
    for key, (target, flags) in discovered.items():
        if target in targets:
            check(actual.get(key) == (target, flags), f"unclassified recipe {key}")
            result[key[0]].append((key[1], flags))
    check({obj for obj, args in result[CRT]} == set(CRT_TARGETS), "missing CRT recipes")
    return result


def hooks(features):
    values = dict.fromkeys(HOOKS, "0")
    for name in ("gfx", "surface", "gui", "font_lease", "shlib"):
        values[name] = features["EXEC"]
    values.update(ime=features["FEP"], kapi_db=features["SQLITE"])
    return values


def branches(src, f, kernel):
    defs = {"OS32_FEATURE_IDE": f["IDE"]}
    if kernel:
        defs.update({"OS32_HOOK_"+k.upper(): v for k, v in hooks(f).items()})
        defs.update(OS32_FEATURE_LOOP=f["LOOP"], OS32_FEATURE_USERSHELL=f["USERSHELL"])
        if f["USB"] == "1" and src in ("sys/hal/input/legacy_ring.c", "sys/hal/input/legacy_keymap.c"):
            defs["INPUT_COOKED_MODS"] = "1"
    return defs


def convert(src, args, features, kernel):
    flags, removed = [], {}
    it = iter(args)
    for a in it:
        if a in ("-MT", "-MF", "-o"):
            removed[a+" "+next(it)] = "output"
        elif a in ("-MMD", "-MP", "-c", src):
            removed[a] = "probe output"
        elif a.startswith(("-DCONFIG_LGY98", "-DPC98_", "-DGF_PRODUCTION",
                           "-DHWDEV_MODULE", "-DOS32_LAN_MODULE", "-DOS32_X87_EMU_LINKED")):
            removed[a] = "product"
        elif a.startswith(("-DOS32_HOOK_", "-DOS32_FEATURE_", "-DINPUT_COOKED_MODS")):
            removed[a] = "branch"
        else:
            flags.append(a)
    flags.extend(f"-D{k}={v}" for k, v in branches(src, features, kernel).items())
    return flags, removed


def prepare():
    if OUT.exists():
        shutil.rmtree(OUT)
    names = inputs()
    for image in IMAGES:
        for n in names:
            copy(ROOT, OUT/image, n)
    pc = OUT/"pc98"
    save(pc/".check-index.json", sorted(set(names) | paths(ROOT)))
    for n in names:
        if not n.endswith((".c", ".h", ".inc", ".dat")) or n in GENERATED + [KAPI, "sdk/include/os32/pc98.h"]:
            continue
        if n.startswith(("tools/", "boot/", "assets/", "docs/")):
            continue
        if n.startswith("sys/platform/") and n != HW:
            continue
        if n.startswith("sys/arch/") and n not in CPU and not re.fullmatch("sys/arch/x86/arch_.*[.]h", n):
            continue
        copy(ROOT, OUT/"compile", n)
    errors = []
    for cmd, files in [(["python3", "sdk/gen_kapi.py", "--target", "x86-pc98"], GENERATED),
                       (["make", "-j1", "ARCH=x86", "PLATFORM=pc98", RESIDENT], [RESIDENT]),
                       (["make", "-j1", "ARCH=x86", "PLATFORM=pc98", *MESSAGES], MESSAGES)]:
        for n in files:
            (pc/n).unlink(missing_ok=True)
        if subprocess.run(cmd, cwd=pc, env=ENV).returncode:
            errors.extend(files)
        else:
            for n in files:
                copy(pc, OUT/"compile", n)
    save(OUT/"generation.json", errors)
    retry = OUT/"retry"
    shutil.copytree(OUT/"compile", retry)
    io = retry/"sys/include/io.h"
    text = io.read_text()
    for name in ("inp", "outp", "inpw", "outpw", "inpd", "outpd", "io_wait", "io_wait_n"):
        text, count = re.subn(r"^static inline [\w ]+ "+name+r"\([^)]*\);$", "", text, flags=re.M)
        check(count == 1, "unexpected io.h "+name)
    text, count = re.subn(r'^#include "platform_io.h".*$', "", text, flags=re.M)
    check(count == 1, "unexpected platform_io.h")
    io.write_text(text)


def dedicated(src):
    if src.startswith("sys/dev/block/fdc"):
        return "PC-98 FDC"
    if src in ("userland/cmds/v86.c", "userland/diag/kstr_v86.c"):
        return "V86"
    if src in ("userland/diag/pegcchk.c", "userland/diag/hwscroll_probe.c",
               "userland/system/gfxdiag_legacy.c", "userland/lib/pc98/display.c"):
        return "PC-98 表示専用"
    return None


def plan():
    inventory = Inventory(OUT/"pc98")
    hw = inventory.lookup(HW)
    check(hw["target"] == "pcat" and hw["header_role"] == "fixed_contract"
          and hw["kind"] == "機種固有実装", "incorrect pcat ownership")
    clocks = ("sys/platform/pc98/time/cpu_calibrate.c", "sys/platform/pc98/sysclk.c")
    check_order(clocks)
    configs = {i: query(i) for i in IMAGES}
    pc = configs["pc98"]
    for key, count in (("C_ARCH", 0), ("C_PLATFORM", 1), ("C_KERNEL", 1)):
        for src in clocks:
            check(pc[key].count(src) == count, f"時刻 2 語 {key}: {src} count {pc[key].count(src)} != {count}")
    recipes_by_src = expand()
    jobs = {}
    excluded = {}
    registrations = inventory.tables["OWN_COMPILE"]
    for image, config in IMAGES.items():
        q = configs[image]
        f = {k: q["FEATURE_"+k][0] for k in FEATURES}
        common = set(q["C_COMMON"])
        selected = set(q["C_SELECTED"]) - set(q["C_COMMON_EXEC_HOOKS"])
        check(common <= selected, "selection missing common sources")
        if f["EXEC"] == "1":
            common.update(f"sys/kern/exec/absent/exec_{k}.c" for k, v in hooks(f).items() if v == "0")
        for src in selected | registrations.keys():
            if not src.endswith(".c") or src not in inventory.paths:
                continue
            if src not in selected and config not in registrations.get(src, []):
                continue
            kind = inventory.lookup(src)["kind"]
            if dedicated(src) or kind in ("機種固有実装", "CPU固有実装", "第三者の物"):
                continue
            if src == CRT or src.startswith(("sys/kern/", "sys/fs/", "sys/input/", "sys/net/", "sys/hal/", "sys/kapi/")):
                common.add(src)
            elif src.startswith(("lib/", "userland/", "sys/dev/")) and (
                    kind in ("共通実装", "開発・検査用実装") or src.startswith(("sys/dev/ata/", "sys/dev/pci/", "sys/dev/block/", "sys/dev/usb/"))):
                common.add(src)
        groups = {"product": common}
        if image == "powermac":
            groups["compile-only"] = set(q["C_COMMON_PC98_PENDING"] + q["C_COMMON_COMPILE_ONLY_PPC"])
        for purpose, sources in groups.items():
            for src in sorted(sources):
                owner = inventory.lookup(src)["kind"]
                choices = recipes_by_src.get(src, [])
                user = src.startswith("userland/") or src == CRT
                if image != "pc98":
                    # C_SELECTED and compile-only units belong to the kernel.
                    # A module built from the same C file has different imports.
                    if src in selected or purpose == "compile-only":
                        choices = [(obj, args) for obj, args in choices if obj.startswith("build/out/obj/")]
                    else:
                        choices = [(obj, args) for obj, args in choices
                                   if ("-D__OS32_USERLAND__" in args) == user]
                if not choices:
                    check(image != "pc98" or "/absent/" in src or src == KAPI, "unclassified "+src)
                    flags = pc["PROGRAM_FLAGS"] if user else pc["KERNEL_CFLAGS"] + pc["INC_KERNEL"]
                    choices = [("substitute", flags)]
                for obj, args in choices:
                    kernel = "-D__KERNEL_BUILD__" in args
                    flags, removed = convert(src, args, f, kernel)
                    key = "/".join((image, purpose, src, obj))
                    check(key not in jobs, "duplicate "+key)
                    jobs[key] = dict(image=image, purpose=purpose, src=src, recipe=obj, owner=owner,
                                     features=f, kernel=kernel, original=args, flags=flags, removed=removed)
    for job in jobs.values():
        original = searches(job, job["original"])
        check(original == searches(job, job["flags"]), "changed search "+job["src"])
    covered = {j["src"] for j in jobs.values()}
    if CRT in covered:
        covered.add(CRT_CHILD)
    for n in inputs():
        if n not in covered and n.endswith((".rs", ".asm", ".S", ".c")):
            if n.endswith(".c"):
                excluded[n] = dedicated(n) or inventory.lookup(n)["kind"] + "・対象構成外"
            else:
                excluded[n] = "Rust" if n.endswith(".rs") else "アセンブリ"
    return configs, jobs, excluded


def command(job, name):
    return ["i386-elf-gcc", *job["flags"], "-H", "-MD", "-MF", "../records/"+name+".d",
            "-c", job["src"], "-o", "../records/"+name+".o"]


def run_one(job, name, retry=False):
    cwd = OUT/("retry" if retry else "compile")
    args = command(job, name)
    p = subprocess.run(args, cwd=cwd, env=ENV, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    prefix = OUT/"records"/name
    prefix.with_suffix(".log").write_bytes(p.stdout)
    save(prefix.with_suffix(".json"), dict(argv=args, status=p.returncode))
    return p.stdout.decode(errors="replace")


def blocked(text):
    return bool(re.search(r"^sys/include/io.h:\d+:\d+: fatal error: platform_io.h:", text, re.M))


def execute(item):
    key, job = item
    if job["src"] == KAPI:
        return
    name = sha256(key.encode()).hexdigest()
    if blocked(run_one(job, name)):
        run_one(job, name+"-retry", True)


CONTROLS = {"missing": '#include "platform_probe_missing.h"',
            "success": "int probe(void) { return 1; }",
            "irq": '#include "io.h"\nvoid probe(void) { irq_restore(irq_save()); }',
            "port": '#include "io.h"\nint probe(void) { return inp(0); }'}


def control(job, name):
    return dict(job, src=name+".c")


def probe(config):
    prepare()
    queries, jobs, excluded = plan()
    save(OUT/"queries.json", queries)
    save(OUT/"jobs.json", jobs)
    save(OUT/"excluded.json", excluded)
    (OUT/"records").mkdir()
    first = next(j for j in jobs.values() if j["kernel"])
    for name, text in CONTROLS.items():
        retry = name in ("irq", "port")
        (OUT/("retry" if retry else "compile")/(name+".c")).write_text(text+"\n")
        run_one(control(first, name), name, retry)
    with ThreadPoolExecutor(max_workers=8) as pool:
        list(pool.map(execute, jobs.items()))


def build(config):
    make("-f", "build/targets/x86-pcat.mk", "ARCH=x86", "PLATFORM=pcat", "common-compile")


def read(path):
    check(path.is_file(), "missing "+path.name)
    return json.loads(path.read_text())


def searches(job, args, cwd=None):
    result = []
    it = iter(args)
    for arg in it:
        check(not arg.startswith(("-iprefix", "-iwithprefix")), "unsupported search prefix "+arg)
        for option in ("-I", "-isystem", "-iquote", "-include", "-imacros", "-idirafter"):
            if arg.startswith(option):
                name = arg[len(option):] or next(it, "")
                check(name, "missing path "+option)
                allowed(cwd or OUT/"compile", name, job["src"] == FEP, option)
                result.append((option, name))
                break
    if job["src"] == FEP:
        check(job["recipe"] != "substitute" and ("-I", "build/out/fep") in result, "resident FEP recipe")
    return result


@cache
def allowed(cwd, name, resident, option=""):
    p = (cwd/name).resolve()
    if p.is_relative_to(CROSS):
        return str(p)
    check(p.is_relative_to(cwd), "outside copy "+name)
    rel = str(p.relative_to(cwd))
    check(rel != "sdk/include/os32/pc98.h", "PC-98 fallback "+name)
    check(not rel.startswith("sys/platform/") or rel in ("sys/platform/pcat", HW), "forbidden path "+name)
    check(not rel.startswith("sys/arch/") or rel.startswith("sys/arch/x86/") or rel == "sys/arch/x86",
          "foreign CPU "+name)
    if rel == "build/out" or rel.startswith("build/out/"):
        check((option == "-I" and name == "build/out/gen/i18n") or (not option and rel in MESSAGES) or
              resident and ((option == "-I" and name == "build/out/fep") or
                            (not option and rel == RESIDENT)), "product output "+name)
    return rel


def classify(text):
    match = re.search(r"^([^:\n]+):(\d+):(?:\d+:)? (?:fatal )?error: (.+)$", text, re.M)
    check(match, "unclassified compiler failure "+text[-250:])
    file, line, error = match.groups()
    reason = error.split(": No such file")[0]
    if "pc98/" in reason:
        kind = "道の固定"
    elif reason.startswith("platform_") and reason.endswith(".h"):
        kind = "契約不足"
    elif reason.endswith("_imports.h"):
        kind = "生成待ち"
    elif file.startswith("sys/arch/x86/") and "PC98" in error:
        kind = "arch 内の PC-98"
    elif re.search(r"PC98_|TVRAM", error):
        kind = "共通の PC-98 値"
    else:
        kind = "C エラー"
    return [kind, reason, os.path.normpath(file), line]


def observe(job, name, retry=False):
    base = OUT/"records"/name
    cwd = OUT/("retry" if retry else "compile")
    result = read(base.with_suffix(".json"))
    args = result["argv"]
    check(searches(job, args, cwd) == searches(job, job["original"]), "changed search "+name)
    if job["src"].endswith("/shell_service.c") and job["recipe"] != "substitute":
        check("-fno-optimize-sibling-calls" in args, "shell service flags")
    if job["recipe"].endswith("/kdebug/kdebug_module.o") and "build/out/obj/" in job["recipe"]:
        check("-Os" in args, "resident debug flags")
    check(args == command(job, name), "changed argv "+name)
    actual = [a for a in args if a.startswith(("-DOS32_HOOK_", "-DOS32_FEATURE_", "-DINPUT_COOKED_MODS"))]
    expected = branches(job["src"], job["features"], job["kernel"])
    check(sorted(actual) == sorted(f"-D{k}={v}" for k, v in expected.items()), "branch mismatch "+name)
    log = base.with_suffix(".log").read_text(errors="replace")
    seen = {allowed(cwd, n, job["src"] == FEP) for n in re.findall(r"^\.+ (.+)$", log, re.M)}
    status = result["status"]
    check(status in (0, 1) and "internal compiler error" not in log, "compiler crashed "+name)
    if status == 0:
        obj = base.with_suffix(".o")
        check(obj.is_file(), "missing "+obj.name)
        hdr = obj.read_bytes()[:20]
        check(hdr[:6] == b"\x7fELF\x01\x01" and hdr[16:] == b"\x01\x00\x03\x00", "invalid ELF "+name)
        deps = base.with_suffix(".d").read_text().replace("\\\n", " ").split(":", 1)[1].split()
        deps = {allowed(cwd, n, job["src"] == FEP) for n in deps}
        check(seen <= deps and job["src"] in deps, "incomplete dependencies "+name)
        cause = ["成功", "", "", ""]
    else:
        cause = classify(log)
    if job["src"] == FEP and job["features"]["FEP"] == "1":
        check(RESIDENT in seen and any(n.endswith("/platform_module_pair.h") for n in seen), "FEP headers")
    if job["src"] == "userland/shell/hwb_exec.c":
        check(HW in seen, "missing pcat contract")
    if job["src"] == CRT and cause[0] == "成功":
        check(CRT_CHILD in seen, "CRT did not include "+CRT_CHILD)
    return dict(cause=cause, waiting=HW in seen, retry=blocked(log))


def report(rows, excluded, targets):
    PROOF.mkdir(parents=True, exist_ok=True)
    lines = ["# x86 pcat 共通 C の観測", "", f"入力 {len(rows)} 件。再試行は初回に加算しない。", ""]
    lines.extend(["|像|用途|入力|初回成功|初回失敗|代用|", "|---|---|---:|---:|---:|---:|"])
    for group in sorted({"/".join(r["key"].split("/")[:2]) for r in rows}):
        selected = [r for r in rows if r["key"].startswith(group+"/")]
        ok = sum(r.get("reached", False) for r in selected)
        sub = sum(r["key"].endswith("/substitute") for r in selected)
        lines.append(f"|{group.replace('/', '|')}|{len(selected)}|{ok}|{len(selected)-ok}|{sub}|")
    lines.append("")
    for phase in ("first", "second"):
        counts = Counter(tuple(r[phase]) for r in rows if phase in r)
        totals = Counter(r[phase][0] for r in rows if phase in r)
        lines.extend(["## "+("初回" if phase == "first" else "io.h の再試行"), "",
                      "、".join(f"{k} {totals[k]}" for k in ("成功", "契約不足", "生成待ち", "道の固定",
                                                            "共通の PC-98 値", "arch 内の PC-98", "C エラー")), "",
                      "|分類|原因|依存元|件数|担当・段|", "|---|---|---|---:|---|"])
        for (kind, cause, src, line), count in counts.most_common():
            owner = {"契約不足": "機種・提供者整備", "生成待ち": "生成器・5", "道の固定": "build・1/2",
                     "共通の PC-98 値": "共通・2", "arch 内の PC-98": "CPU・3", "成功": "―"}.get(kind, "入力担当・要調査")
            lines.append(f"|{kind}|{cause}|{src}{':'+line if line else ''}|{count}|{owner}|")
        lines.append("")
    lines += ["## ATA・ISO9660 と CRT の用途別結果", "",
              "|像|用途|入力|レシピ|初回|再試行|内包を確認した C|", "|---|---|---|---|---|---|---|"]
    for row in rows:
        image, purpose, unit = row["key"].split("/", 2)
        src, recipe = unit.split(".c/", 1)
        if src.startswith(("sys/dev/ata/", "sys/fs/isofs/")) or "included" in row:
            first, second = (" ".join(row.get(k, ["―"])[:2]).strip() for k in ("first", "second"))
            if recipe == "substitute":
                recipe = "核用代用"
            lines.append(f"|{image}|{purpose}|{src}.c|{recipe}|{first}|{second}|{row.get('included', '')}|")
    lines.append("")
    lines += ["## 契約別の到達状況", ""]
    for names in ("io pic irq_limits boot_layout memory_desc paging_window ledger mem_stat",
                  "console display_fallback gfx_init ime_render input_caps kprintf osri",
                  "atapi_bus ide_bus ext2 install_layout install_management fm_probe",
                  "hwb hwb_pci hwb_session usb_identity link_inline build_info ver",
                  "fault_screen kernel_entry v86_isr ide_ports"):
        counts = Counter(r[phase][1] for phase in ("first", "second") for r in rows if phase in r)
        lines.append("- " + "、".join(f"{n} {counts['platform_'+n+'.h']}" for n in names.split()))
    lines += ["", "初回と再試行で止まった件数。0 は欠落の診断なし。", "",
              f"platform_hwb_addr.h 提供者待ち {sum(r.get('waiting', False) for r in rows)} 件。",
              "失敗の先は未到達。定数・割り込み配線・起動順は別途監査。",
              "対象別の機能、定義、代用と初回到達の有無は分割 JSON に記録。"]
    save(PROOF/"targets.json", targets)
    lines += ["", "## 構成と提供者", "", "|構成|CPU|機種|SDK target|ABI|提供者|製品照会|未提供理由|",
              "|---|---|---|---|---|---|---|---|"]
    lines.extend("|" + "|".join([name, *row]) + "|" for name, row in targets.items())
    (PROOF/"LIST.md").write_text("\n".join(lines)+"\n")
    save(PROOF/"excluded.json", excluded)
    parts = {}
    for offset in range(0, len(rows), 150):
        part = PROOF/f"part-{offset:04}.json"
        save(part, rows[offset:offset+150])
        parts[part.name] = sha256(part.read_bytes()).hexdigest()
    save(PROOF/"index.json", dict(count=len(rows), parts=parts, owners=Counter(r["owner"] for r in rows),
                                  unclassified=[], totals=Counter(r["first"][0] for r in rows)))
    sizes = [p.stat().st_size for p in PROOF.iterdir()]
    check(max(sizes) < 256*1024 and sum(sizes) < 4*1024*1024, "evidence exceeds collection budget")
    print((PROOF/"index.json").read_text())


POWER_MAC = ("ppc", "powermac", "ppc-powermac", "powerpc-sysv", "powermac", "可", "なし")
EXPECTED_TARGETS = {
    "pc98": ("x86", "pc98", "x86-pc98", "i386-cdecl", "pc98", "可", "なし"),
    "pcat": ("x86", "pcat", "x86-pcat", "未登録", "未登録", "否", "SDK 未登録"),
    "core": POWER_MAC, "link": POWER_MAC, "sh": POWER_MAC, "link-sh": POWER_MAC,
    "powermac": POWER_MAC, "neg1": POWER_MAC,
}


def verify_targets():
    generator = ROOT / "sdk/gen_kapi.py"
    # The generator runs on import. Read only its provider declaration.
    providers = next(ast.literal_eval(node.value) for node in ast.walk(ast.parse(generator.read_text()))
                     if isinstance(node, ast.Assign) and isinstance(node.targets[0], ast.Name)
                     and node.targets[0].id == "KAPI_PROVIDERS")
    targets = {}
    for name, (cpu, machine) in TARGETS.items():
        key = f"{cpu}-{machine}"
        profile = PROFILES.get(key, {})
        try:
            product_target(name)
            product = "可"
        except Failure:
            product = "否"
        targets[name] = (cpu, machine, key, profile.get("call_abi") or "未登録",
                         providers.get(key, "未登録"), product, "なし" if key in PROFILES else "SDK 未登録")
    for name, expected in EXPECTED_TARGETS.items():
        check(targets.get(name) == expected, f"wrong target {name}: {targets.get(name)}")
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp) / "gen"
        result = subprocess.run([sys.executable, "-B", generator, "--target", "x86-pcat", "--out-dir", out],
                                capture_output=True, text=True)
        check(result.returncode == 1 and result.stderr == "ERROR: unknown target x86-pcat\n"
              and not out.exists(), f"wrong pcat rejection: {result.stderr}")
    return targets


def verify(config):
    targets = verify_targets()
    queries, jobs, excluded = plan()
    for image, q in queries.items():
        sources = {j["src"] for j in jobs.values() if j["image"] == image and j["purpose"] == "product"}
        f = {k: q["FEATURE_"+k][0] for k in FEATURES}
        absent = {f"sys/kern/exec/absent/exec_{k}.c" for k, v in hooks(f).items()
                  if v == "0" and f["EXEC"] == "1"}
        check({s for s in sources if "/exec/absent/" in s} == absent, "absent hooks "+image)
        if f["LOOP"] == "1":
            check("sys/dev/block/ext2_medium_loop.c" in sources, "LOOP branch "+image)
        if f["USB"] == "1":
            check({"sys/hal/input/legacy_ring.c", "sys/hal/input/legacy_keymap.c"} <= sources, "USB branch "+image)
        check(set(q["C_COMMON_CORE"]) <= sources, "missing CORE "+image)
    check({q["FEATURE_USERSHELL"][0] for q in queries.values()} == {"0", "1"}, "USERSHELL coverage")
    check(jobs and jobs == read(OUT/"jobs.json") and queries == read(OUT/"queries.json")
          and excluded == read(OUT/"excluded.json"), "input mismatch")
    errors = read(OUT/"generation.json")
    if errors:
        PROOF.mkdir(parents=True, exist_ok=True)
        save(PROOF/"generation.json", errors)
        raise Failure("generation failed "+str(errors))
    first = next(j for j in jobs.values() if j["kernel"])
    expected_files = set(CONTROLS)
    for name in CONTROLS:
        result = observe(control(first, name), name, name in ("irq", "port"))
        cause = result["cause"]
        if name == "port":
            check("implicit declaration of function 'inp'" in cause[1], "port not rejected")
        elif name == "missing":
            check(cause[:2] == ["契約不足", "platform_probe_missing.h"], "missing header control")
        else:
            check(cause[0] == "成功", "control failed "+name)
    rows = []
    for key, j in jobs.items():
        name = sha256(key.encode()).hexdigest()
        row = dict(key=key, features=j["features"], owner=j["owner"],
                   flags=sha256(" ".join(j["flags"]).encode()).hexdigest(),
                   definitions=[a for a in j["flags"] if a.startswith("-D")])
        if j["src"] == KAPI:
            row["first"] = ["生成待ち", "x86-pcat", KAPI, ""]
        else:
            expected_files.add(name)
            result = observe(j, name)
            row.update(first=result["cause"], waiting=result["waiting"],
                       reached=result["cause"][0] == "成功")
            if j["src"] == CRT:
                row["included"] = CRT_CHILD
            if j["src"] == FEP:
                row["resident"] = j["features"]["FEP"] == "1"
            if result["retry"]:
                expected_files.add(name+"-retry")
                second = observe(j, name+"-retry", True)
                row.update(second=second["cause"], waiting=result["waiting"] or second["waiting"])
            if j["src"] == "sys/kern/mm/pgalloc.c":
                check(row.get("second", ["", ""])[1] == "platform_ledger.h", "ledger not reached")
        rows.append(row)
    check(expected_files == {p.stem for p in (OUT/"records").glob("*.json")}, "extra result")
    check(any(r["first"][0] == "成功" and "/lib/crc32.c/" in r["key"] for r in rows), "no common success")
    report(rows, excluded, targets)


if __name__ == "__main__":
    if sys.argv[1:] == ["pcat", "probe"]:
        probe("pcat")
    else:
        main(build, verify)
