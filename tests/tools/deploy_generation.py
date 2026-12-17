"""公開パスごとに目録・inventory・配信内容が同じ世代を指す。"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
from types import SimpleNamespace
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.support.media import Failure, main
from serialfs_host import HostFS
import deploy_manifests as manifests
import prune_stale


def inventory(fs):
    prefix = b"/.os32-manifest/"
    descriptor = fs.read(prefix + b"new", 0, 32)[1]
    while True:
        magic, _, state, token, length, error = struct.unpack("<4sHH16sIi", descriptor)
        if magic != b"HMD1" or error or state not in (0, 1):
            raise Failure("inventory generation failed")
        suffix = token.hex().encode()
        if state == 1:
            break
        descriptor = fs.read(prefix + b"status/" + suffix, 0, 32)[1]
    data = fs.read(prefix + b"data/" + suffix, 0, length)[1]
    if len(data) != length or data[:4] != b"HMT1":
        raise Failure("incomplete inventory")
    records = {}
    offset = 24
    while offset < length:
        kind, _, n, size, _, crc = struct.unpack_from("<BBHIII", data, offset)
        offset += 16
        name = data[offset:offset + n].decode()
        if kind == 1:
            records[name] = size, crc
        offset += n
    return records


def inspect(root, expected):
    fs = HostFS(str(root))
    try:
        checksums = {name: (len(data), zlib.crc32(data)) for name, data in expected.items()}
        if inventory(fs) != checksums:
            raise Failure(f"{root.name}: inventory differs")
        for name, data in expected.items():
            if fs.read(b"/" + name.encode(), 0, len(data) + 1)[1] != data:
                raise Failure(f"{root.name}: changed {name}")
    finally:
        fs.close()


def stage(root, label, content, omitted=False):
    import hostdrv_deploy as deploy

    root.mkdir()
    files = {"gshell.bin": content, "common": b"shared"}
    rows = []
    expected = []
    for name, data in files.items():
        expected.append(dict(guest="/" + name, size=len(data), sha256=hashlib.sha256(data).hexdigest()))
        if omitted and name == "common":
            continue
        path = root / name
        path.write_bytes(data)
        rows.append(("/" + name, str(path)))
    with patch.object(deploy, "HOSTDRV_DIR", str(root)), patch.object(deploy, "build_id", return_value="abcdef"):
        if not deploy.write_manifest_file(rows):
            raise Failure("fixture manifest failed")
    files[".deploy/manifest.txt"] = (root / ".deploy/manifest.txt").read_bytes()
    label.write_text(json.dumps(dict(format=1, files=expected)))
    return files


def run(root, label, dest):
    return subprocess.run([sys.executable, "-B", ROOT / "tools/prepare_hostdrv_tree.py",
                           "--root", root, "--deploy-set", label, "--publish", dest]).returncode


def check_external(root):
    sdk = root / "build/sdk/lib.a"
    sdk.parent.mkdir(parents=True)
    sdk.write_bytes(b"old")
    marker = root / manifests.READY
    marker.parent.mkdir()
    for name in ("apps", "game"):
        module = root / name
        module.mkdir()
        (module / "deploy.yaml").write_text(
            f"filesystem:\n  files:\n  - host: {name}/{name}.bin\n    guest: /usr/bin/\n"
            + ("  - host: game/map.db\n    guest: /db/map.db\n" if name == "game" else ""))
        (module / f"{name}.bin").touch()
    (root / "game/map.db").touch()
    heads = {"apps": b"a", "game": b"b"}
    dirty = set()

    def git(args):
        name = Path(args[2]).name
        if args[3] == "rev-parse":
            return heads[name]
        return b"M file" if name in dirty else b""

    with patch.object(subprocess, "check_output", git):
        marker.write_text(json.dumps(manifests.external_inputs(root)))
        if len(manifests.deploy_paths(root)) != 4:
            raise Failure("complete external layer omitted")
        sdk.write_bytes(b"new")
        if len(manifests.deploy_paths(root)) != 2:
            raise Failure("changed SDK accepted")
        sdk.write_bytes(b"old")
        heads["game"] = b"c"
        if len(manifests.deploy_paths(root)) != 2:
            raise Failure("changed HEAD accepted")
        heads["game"] = b"b"
        dirty.add("apps")
        if len(manifests.deploy_paths(root)) != 2:
            raise Failure("dirty apps accepted")
        dirty.clear()
        (root / "apps/apps.bin").unlink()
        if len(manifests.deploy_paths(root)) != 2:
            raise Failure("missing output accepted")

    dest = root / "host"
    expected = {guest for _, guest in manifests.external_files(root)}
    for guest in expected | {"/db/private.db"}:
        path = dest / guest[1:]
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    mount = root / "nhd"
    shutil.copytree(dest, mount)
    nhd = SimpleNamespace(MOUNT_POINT=str(mount), NHD_LOCAL="fixture")

    def mounted_command(args, **kwargs):
        if args != ["sync"]:
            path = Path(args[-1])
            if args[:-1] != ["sudo", "rm", "-f", "--"] or mount not in path.parents:
                raise Failure("unexpected mounted command")
            path.unlink()
        return subprocess.CompletedProcess(args, 0)

    with patch.object(prune_stale, "PROJ_DIR", str(root)), patch.dict(os.environ, HOSTDRV_DIR=str(dest)):
        if prune_stale.prune_hostdrv(set(), True) != len(expected):
            raise Failure("external cleanup mismatch")
        with patch.object(subprocess, "run", mounted_command):
            if prune_stale.prune_mounted_nhd(set(), True, nhd) != len(expected):
                raise Failure("NHD cleanup mismatch")
    for tree in (dest, mount):
        if {p for p in tree.rglob("*") if p.is_file()} != {tree / "db/private.db"}:
            raise Failure("unexpected files after cleanup")
def manifest_bounds(root):
    import hostdrv_deploy as deploy

    source = root / "sample"
    source.write_bytes(b"x")
    rows = [(f"/{i:063d}", source) for i in range(641)]
    with patch.object(deploy, "HOSTDRV_DIR", str(root)), patch.object(deploy, "build_id", return_value="a" * 63):
        if not deploy.write_manifest_file(rows[:640]):
            raise Failure("640 entries rejected")
        label = Path(deploy.manifest_path())
        if len(label.read_bytes().split(b"---\n")[1].splitlines()) != 640:
            raise Failure("manifest truncated")
        label.unlink()
        if deploy.write_manifest_file(rows) or label.exists():
            raise Failure("641 entries accepted")
        # 正規の行では本文上限に達しないので、UTF-8 の実測値に上限を合わせる。
        rows = [("/日本語", source)]
        if not deploy.write_manifest_file(rows):
            raise Failure("byte fixture rejected")
        size = label.stat().st_size
        label.unlink()
        for cap in (size, size - 1):
            with patch.object(deploy, "manifest_limits", return_value=(640, cap)):
                if deploy.write_manifest_file(rows) != (cap == size):
                    raise Failure("manifest byte boundary")
            if label.exists():
                label.unlink()


def verify(config):
    with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, HOSTDRV_DIR=tmp):
        parent = Path(tmp)
        check_external(parent / "external")
        manifest_bounds(parent)
        a, b = parent / "A", parent / "B"
        first, second = parent / "first.json", parent / "second.json"
        work = parent / "stage"
        old = stage(work, first, b"old")
        if run(work, first, a) or not a.is_dir() or work.exists():
            raise Failure("A publication failed")
        inspect(a, old)
        incomplete = parent / "incomplete"
        stage(incomplete, second, b"new", omitted=True)
        if run(incomplete, second, b) == 0 or b.exists() or not incomplete.is_dir():
            raise Failure("incomplete generation accepted")
        inspect(a, old)
        new = stage(work, second, b"new")
        if run(work, first, b) == 0 or b.exists() or not work.is_dir():
            raise Failure("wrong deploy-set accepted")
        inspect(a, old)
        if run(work, second, a) == 0:
            raise Failure("existing generation replaced")
        inspect(a, old)
        nested = a / "B"
        if run(work, second, nested) == 0 or nested.exists() or not work.is_dir():
            raise Failure("nested destination accepted")
        inspect(a, old)
        empty = parent / "empty"
        empty.mkdir()
        if run(work, second, empty) == 0 or not empty.is_dir() or any(empty.iterdir()):
            raise Failure("existing empty destination replaced")
        if run(work, second, b) or not b.is_dir() or work.exists():
            raise Failure("B publication failed")
        inspect(a, old)
        inspect(b, new)


if __name__ == "__main__":
    main(lambda config: None, verify)
