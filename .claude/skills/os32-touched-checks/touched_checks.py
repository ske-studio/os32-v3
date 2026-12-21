#!/usr/bin/env python3
"""変更したパスから、登録済みの検査 (id/構成) を CI と同じ影響選択で列挙する。読むだけ。

使い方: python3 -B .claude/skills/os32-touched-checks/touched_checks.py [--base REV] [パス ...]
  パスを省くと merge-base(origin/main, HEAD) からの差分と未追跡のファイルを使う。
"""
import argparse
import os
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(subprocess.check_output(["git", "rev-parse", "--show-toplevel"], text=True).strip())
sys.path.insert(0, str(ROOT))
from tests.support.impact import candidate_direct, comparison  # noqa: E402
from tests.support.registry import load  # noqa: E402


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


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--base")
    ap.add_argument("--all", action="store_true", help="CI の影響選択の全件も出す")
    ap.add_argument("--weekly-rows", action="store_true", help="直接の行のうち週次専用 (weekly_only) の「<id> <構成>」だけを出す (候補の受入で pc98emu に渡す一覧、ROLES §0)")
    ap.add_argument("paths", nargs="*")
    args = ap.parse_args()
    base, changes = (None, dict.fromkeys(args.paths)) if args.paths else changed(args.base)
    paths = args.paths or list(changes)
    if not paths:
        print("変更なし")
        return 0
    rows = load(ROOT)
    direct = defaultdict(set)
    for check_id, config in candidate_direct(rows, ROOT, base, changes):
        direct[check_id].add(config)
    weekly = {row["id"]: set(row.get("weekly_only", ())) for row in rows}
    if args.weekly_rows:
        for check_id in sorted(direct):
            for config in sorted(direct[check_id] & weekly.get(check_id, set())):
                print(f"{check_id} {config}")
        return 0
    regular, weekly_only = [], []
    for check_id in sorted(direct):
        if direct[check_id] - weekly.get(check_id, set()):
            regular.append(check_id)
        else:
            weekly_only.append(check_id)
    print(f"■ 直接 (通常の回で実行): {len(regular)} 件")
    if regular:
        print("python3 -B -m tests.infra.ci run" + "".join(f" --check {key}" for key in regular))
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
