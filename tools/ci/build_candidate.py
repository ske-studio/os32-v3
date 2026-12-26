#!/usr/bin/env python3
"""Assemble a post-migration candidate. Never push or resume a partial application."""
import argparse
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import tomllib

GENERATED = "tests/registry.config_sources.toml"


def git(*args):
    return subprocess.check_output(["git", *args]).decode().strip()


def require(ok, why):
    if not ok:
        raise SystemExit(why)


def clean(sha):
    require(git("rev-parse", "HEAD") == sha and not git("status", "--porcelain", "-uall"),
            f"expected clean HEAD {sha}")


def review(*args):
    subprocess.run(["git", "diff", *args], check=True)
    require(input("確認した差分で続行しますか [yes] ") == "yes", "中止")


def resolve_registry():
    registry = Path("tests/registry.toml")
    if git("diff", "--name-only", "--diff-filter=U") != str(registry):
        return False
    # Only a regular file with all three index stages can be an insertion conflict.
    entries = git("ls-files", "-u").splitlines()
    if len(entries) != 3 or any(not line.startswith("100644 ") for line in entries):
        return False
    lines = iter(registry.read_bytes().splitlines(keepends=True))
    merged = []
    count = 0
    for line in lines:
        if not line.startswith(b"<<<<<<< "):
            merged.append(line)
            continue
        count += 1
        for marker in (b"||||||| ", b">>>>>>> "):
            start = len(merged)
            for part in lines:
                if part.startswith(marker):
                    break
                merged.append(part)
            else:
                return False
            if len(merged) == start or not merged[-1].endswith(b"\n"):
                return False
            if marker == b"||||||| " and next(lines, None) != b"=======\n":
                return False
    if not count:
        return False
    data = b"".join(merged)
    checks = tomllib.loads(data.decode())["check"]
    require(len({row["id"] for row in checks}) == len(checks), "duplicate registry id")
    registry.write_bytes(data)
    git("add", "--", str(registry))
    print("merged registry additions:", count, flush=True)
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tree", type=Path)
    parser.add_argument("base")
    parser.add_argument("stages", nargs="+", metavar="NAME=SHA")
    args = parser.parse_args()
    os.chdir(args.tree)
    require(Path(git("rev-parse", "--show-toplevel")) == Path.cwd(), "use candidate root")
    message = os.environ.get("CANDIDATE_MSG")
    require(not message or Path(message).is_file(), "CANDIDATE_MSG はコミット文のファイルのパス (本文の文字列でなく)")
    subprocess.run(["git", "-C", str(args.tree), "fetch", "-q", "origin", "main"], check=True)
    origin = subprocess.run(["git", "-C", str(args.tree), "rev-parse", "origin/main"], check=True,
                            capture_output=True, text=True).stdout.strip()
    require(origin == args.base, f"基点が origin/main ({origin}) と違う。最新の main から組み直す")
    clean(args.base)
    require(not git("branch", "--show-current"), "expected detached HEAD")
    git("cat-file", "-e", f"{args.base}:{GENERATED}")
    for stage in args.stages:
        name, _, sha = stage.partition("=")
        require(name and len(sha) == len(args.base) and all(c in "0123456789abcdef" for c in sha), stage)
        try:
            parents = git("rev-list", "--parents", "-1", sha).split()
        except subprocess.CalledProcessError:
            raise SystemExit(f"unreadable stage {stage}") from None
        require(len(parents) == 2 and parents[0] == sha, stage)
    with tempfile.TemporaryDirectory() as folder:
        patch = Path(folder).resolve() / "stage.patch"
        require(not patch.is_relative_to(Path.cwd()), "set TMPDIR outside candidate")
        for stage in args.stages:
            sha = stage.partition("=")[2]
            print(stage, flush=True)
            with patch.open("wb") as stream:
                subprocess.run(["git", "diff", "--binary", "--full-index", "--no-renames",
                                sha+"^", sha, "--", ".", ":(exclude)"+GENERATED], stdout=stream, check=True)
            if not patch.stat().st_size:
                print("empty", stage)
                continue
            rc = subprocess.run(["git", "-c", "merge.conflictStyle=diff3", "apply",
                                 "--3way", "--index", patch]).returncode
            if rc and not (rc == 1 and resolve_registry()):
                raise SystemExit(f"failed {stage}: restart from clean base with resolved commits")
    # gitlink が進んだ時は、外の木も索引の版に合わせてから表を作る。
    if git("ls-files", "-s", "os32-userland").startswith("160000"):
        subprocess.run(["git", "submodule", "update", "-q", "--init", "os32-userland"], check=True)
    require(not git("ls-files", "-u") and not git("ls-files", "--others", "--exclude-standard"),
            "unresolved or untracked inputs")
    git("diff", "--exit-code")
    tree = git("write-tree")
    review("--cached")
    generate = [sys.executable, "-B", "-m", "tools.ci.config_sources"]
    subprocess.run(generate, check=True)
    review("--", GENERATED)
    require(git("write-tree") == tree and git("rev-parse", "HEAD") == args.base, "index or base changed")
    git("add", "--", GENERATED)
    git("diff", "--exit-code")
    tree = git("write-tree")
    message = os.environ.get("CANDIDATE_MSG")
    subprocess.run(["git", "commit", *(["-F", message] if message else [])], check=True)
    sha = git("rev-parse", "HEAD")
    require(git("rev-parse", "HEAD^") == args.base and git("rev-parse", "HEAD^{tree}") == tree,
            "unexpected commit")
    clean(sha)
    log = Path(git("rev-parse", "--absolute-git-dir")) / f"config_sources-{sha}.log"
    with log.open("w") as stream:
        result = subprocess.run([*generate, "--check"], stdout=stream, stderr=subprocess.STDOUT)
        print(sha, "rc", result.returncode, file=stream)
    print(sha, "rc", result.returncode, log, flush=True)
    require(result.returncode == 0, "照合失敗。push 禁止")
    for command in (["lint"], ["plan", "--base", args.base, "--gate", "push", "--output",
                              str(log.parent / ("plan-"+sha))]):
        clean(sha)
        subprocess.run([sys.executable, "-B", "-m", "tests.infra.ci", *command], check=True)
    clean(sha)
    print(sha, "OK")


if __name__ == "__main__":
    main()
