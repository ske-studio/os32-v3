#!/usr/bin/env python3
"""検査済みの全量配備元を同一ファイルシステムの未使用パスへ公開する。"""
import argparse
import ctypes
import os
from pathlib import Path
import subprocess
import sys


def publish(root, destination, deploy_set):
    if root.is_symlink() or not root.is_dir():
        raise ValueError(f"作業根には実ディレクトリを指定: {root}")
    # 全量配備の目録がある親は、すでに配信できる木。その中の追加・移動を防ぐ。
    for path in (root, destination):
        directory = path.parent.resolve(strict=True)
        for parent in (directory, *directory.parents):
            if (parent / ".deploy/manifest.txt").is_file():
                raise ValueError(f"配備済みの木 {parent} と重なる: {path}")
    validator = Path(__file__).with_name("deploy_source_check.py")
    subprocess.run([sys.executable, "-B", validator, "--root", root,
                    "--deploy-set", deploy_set], check=True)

    # Linux/WSL の renameat2。空ディレクトリを含む既存の公開先も保持する。
    rename = ctypes.CDLL(None, use_errno=True).renameat2
    at_fdcwd, rename_noreplace = -100, 1
    if rename(at_fdcwd, os.fsencode(root), at_fdcwd, os.fsencode(destination),
              rename_noreplace) != 0:
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error), str(destination))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", required=True, type=Path)
    parser.add_argument("--deploy-set", required=True, type=Path)
    parser.add_argument("--publish", required=True, type=Path)
    args = parser.parse_args()
    try:
        publish(args.root, args.publish, args.deploy_set)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"prepare-hostdrv: {exc}", file=sys.stderr)
        return 1
    print(f"公開: {args.publish.resolve()}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
