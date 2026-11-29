"""公開パスごとに目録・inventory・配信内容が同じ世代を指す。"""
import hashlib
import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
from tests.support.media import Failure, main
from serialfs_host import HostFS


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


def verify(config):
    with tempfile.TemporaryDirectory() as tmp, patch.dict(os.environ, HOSTDRV_DIR=tmp):
        parent = Path(tmp)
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
