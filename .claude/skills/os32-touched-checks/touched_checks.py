#!/usr/bin/env python3
"""変更したパスから、登録済みの検査 (id/構成) を CI と同じ影響選択で列挙する。読むだけ。

使い方: python3 -B .claude/skills/os32-touched-checks/touched_checks.py [--base REV] [パス ...]
  パスを省くと merge-base(origin/main, HEAD) からの差分と未追跡のファイルを使う。
"""
import argparse
import os
import re
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True).strip())
sys.path.insert(0, str(ROOT))
from tests.support.impact import candidate_direct, comparison  # noqa: E402
from tests.support.registry import load  # noqa: E402


# 何を触っても選ばれる構造・基盤の検査。候補の CI が必ず回すので手元では回さない (DECISIONS U98)。
CI_ONLY = {"link_layers", "include_layers", "c_dialect", "ring3_instructions", "x86_pcat_common_compile",
           "gfx_provider_boundary", "build_sources", "collection_contract"}


# sdk/gen_kapi.py が書く物。これだけが理由の検査は、候補の push の前に道具が 1 回回す (DECISIONS U130)。
KAPI_GENERATED = {"sys/include/kapi_call_generated.h", "sys/include/ppc_kapi_adapter_generated.h", "sys/kapi/kapi_generated.c",
                  "sys/kern/exec/exec_kapi_init.inc", "sdk/include/os32/os32_kapi_generated.h", "sdk/include/os32/os32_kapi_slots.h",
                  "sdk/include/os32/os32_generations.h", "sdk/include/os32/os32_unit_stamp.h", "sdk/os32_generations.py",
                  "sdk/crt/generations.inc", "sdk/link/generations.ld", "sdk/rust/os32api/src/generations.rs",
                  "sdk/rust/os32api/src/kapi_generated.rs"}


def build_entry(path):
    """命令やソースの名前を足すだけでも触る、組み立ての一覧と規則。"""
    return path.startswith("build/") or path.endswith(".mk") or Path(path).name == "Makefile" or path == "userland/deploy.yaml"


def rule_added(base):
    """-I かコンパイルの行を、組み立ての規則に足したか (U126)。"""
    diff = os.fsdecode(git("diff", "--no-renames", "-U0", base, "--", "Makefile", "*.mk"))
    return re.search(r"^\+(?!\+\+ ).*(\s-I|\$\(CC\))", diff, re.M)


def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])


def changed(base):
    base = git("rev-parse", "--verify", base + "^{commit}").decode().strip() if base else git("merge-base", "origin/main", "HEAD").decode().strip()
    tracked = git("diff", "--no-renames", "--name-status", "-z", base, "--")
    added = git("ls-files", "--others", "--exclude-standard", "-z")
    fields = os.fsdecode(tracked).split("\0")[:-1]
    changes = dict(zip(fields[1::2], fields[::2]))
    changes.update(dict.fromkeys(os.fsdecode(added).split("\0")[:-1], "A"))
    return base, changes


def flags_changed(base):
    diff = git("diff", "-U0", base, "--", "build", "Makefile", "sdk/link").decode(errors="replace")
    return any(line[:1] in "+-" and line[:3] not in ("+++", "---") and re.search(r"FLAGS\w*\s*[:+?]?=|--gc-sections|\*\(\.", line)
               for line in diff.splitlines())


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base")
    ap.add_argument("--all", action="store_true", help="CI の影響選択の全件も出す")
    ap.add_argument("--weekly-rows", action="store_true", help="直接の行のうち週次専用 (weekly_only) の「<id> <構成>」だけを出す (候補の受入で pc98emu に渡す一覧、ROLES §0)")
    ap.add_argument("--push", action="store_true", help="候補の push の前に回す検査の id だけを 1 行に 1 つ出す (KAPI の生成物だけが理由の物も含む。push_candidate.sh が使う)")
    ap.add_argument("paths", nargs="*")
    args = ap.parse_args()
    base, changes = (None, dict.fromkeys(args.paths)) if args.paths else changed(args.base)
    paths = args.paths or list(changes)
    if not paths:
        if not args.push:
            print("変更なし")
        return 0
    rows = load(ROOT)
    automatic = [row for row in rows if row["gates"]]
    direct = defaultdict(set)
    for check_id, config in candidate_direct(automatic, ROOT, base, changes):
        direct[check_id].add(config)
    weekly = {row["id"]: set(row.get("weekly_only", ())) for row in rows}
    if args.weekly_rows:
        for check_id in sorted(direct):
            for config in sorted(direct[check_id] & weekly.get(check_id, set())):
                print(f"{check_id} {config}")
        return 0
    # 組み立ての入口だけが理由の検査は CI に任せる (DECISIONS U99)。入口だけの変更なら全部を手元に出す。
    others = {path: status for path, status in changes.items() if not build_entry(path)}
    own = {check_id for check_id, _ in candidate_direct(automatic, ROOT, base, others)} if others else set(direct)
    hand = {path: status for path, status in others.items() if path not in KAPI_GENERATED}
    by_hand = {check_id for check_id, _ in candidate_direct(automatic, ROOT, base, hand)} if hand else own
    regular, kapi_only, weekly_only, ci_only, entry_only = [], [], [], [], []
    for check_id in sorted(direct):
        if direct[check_id] - weekly.get(check_id, set()):
            (ci_only if check_id in CI_ONLY else regular if check_id in by_hand else kapi_only if check_id in own else entry_only).append(check_id)
        else:
            weekly_only.append(check_id)
    if args.push:
        print("\n".join(sorted(regular + kapi_only)))
        return 0
    print(f"■ 直接 (通常の回で実行): {len(regular)} 件")
    if regular:
        print("python3 -B -m tests.infra.ci run" + "".join(f" --check {key}" for key in regular))
    if kapi_only:
        print(f"■ KAPI の生成物だけが理由 (手元で回さない。候補の push の前に道具が 1 回、U130): {len(kapi_only)} 件")
    if ci_only:
        print(f"■ CI に任せる (手元で回さない): {' '.join(ci_only)}")
        print("  新しいソースを足した段だけ src_owner と build_sources を 1 回")
        if base and "x86_pcat_common_compile" in ci_only and rule_added(base):
            print("  規則に -I かコンパイルの行を足している: 完了の前に 1 回 (約 1 分、U126)")
            print("python3 -B -m tests.infra.ci run --check x86_pcat_common_compile")
        if "include_layers" in ci_only and any(status == "A" and path.startswith("sys/platform/powermac/") for path, status in changes.items()):
            print("  PowerMac にソースを足している: 完了の前に 1 回 (約 1 分、U126)")
            print("python3 -B -m tests.infra.ci run --gate weekly --check include_layers --config powermac")
    if entry_only:
        print(f"■ 組み立ての入口だけが理由 (CI に任せる): {' '.join(entry_only)}")
        print("  旗・リンク・順の規則を変えた段だけ、関係する物を名指しで回す")
        if base and flags_changed(base):
            print("  組み立ての旗かリンクの規則が変わっている: make clean の後に、push の前に全部を 1 回 (U127)")
            print("python3 -B -m tests.infra.ci run" + "".join(f" --check {key}" for key in sorted({*entry_only, "ring3_instructions"})))
    print(f"■ 週次専用 (直接の構成がすべて週次専用): {len(weekly_only)} 件")
    for check_id in weekly_only:
        print(f"  {check_id} ({', '.join(sorted(direct[check_id]))})")
    sel = comparison(ROOT, rows, base or "HEAD", None, False, changes=changes)
    by_id = defaultdict(list)
    for check_id, config in sel["entries"]:
        by_id[check_id].append(config)
    print(f"■ CI の影響選択: 変更 {len(paths)} 件 → 検査 {len(by_id)} 件 ({len(sel['entries'])} 構成)")
    if sel.get("full"):
        print("  ※ 全体に効く変更 (full)。個別に回すより節目の全体検査 (PM) に回す判断をする")
    scopes = sorted(sel["paths"].items())
    for path, why in scopes[:20]:
        print(f"  {path}: {why}")
    if len(scopes) > 20:
        print(f"  … ほか {len(scopes) - 20} 件")
    if not args.all:
        print("  (全件は --all。候補の CI がこれを回す)")
        return 0
    for check_id in sorted(by_id):
        print(f"python3 -B -m tests.infra.ci run --check {check_id}   # {', '.join(sorted(by_id[check_id]))}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
