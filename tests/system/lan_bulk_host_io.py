"""LAN_STREAM_DESIGN §2-4 and §6, real directory-fd I/O."""
import errno
import os
from pathlib import Path
import struct
import sys
import tempfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import main
import host_bulk as b
import serialfs_host as sfs
from host_bulk_io import BulkIO
from serialfs_host import ERR_ROFS, HostFS


def operations(io, root):
    def start(path, kind=b.FILE_R, flags=0):
        return io.open(path, kind, flags, 0, None)

    assert start(b"/") == -8
    assert start(b"missing") == -2
    assert start(b"p", b.IMAGE_R) == -2
    assert start(b"denied", b.FILE_W) == ERR_ROFS, "missing ROFS"
    (root / "link").symlink_to(root.parent)
    for outside in (b"link/out", b"../out"):
        assert start(outside, b.FILE_W, b.TRUNC) < 0
        assert not (root.parent / "out").exists(), "wrote outside the root"
    os.mkfifo(root / "fifo")
    assert start(b"fifo") == -1
    path = root / "p"
    fd, size, _ = start(b"p", b.FILE_W)
    try:
        write = os.pwrite
        with patch.object(os, "pwrite", lambda fd, data, pos: write(fd, data[:2], pos)):
            assert io.write(fd, 0, b"abcdef") == 6, "short write lost"
        assert path.read_bytes() == b"abcdef"
        with patch.object(os, "pwrite", side_effect=OSError(errno.ENOSPC, "full")):
            assert io.write(fd, 6, b"!") == sfs.ERR_NOSPC
    finally:
        os.close(fd)
    fd, size, _ = start(b"p", b.FILE_W, b.TRUNC)
    os.close(fd)
    assert size == path.stat().st_size == 0, "existing file not truncated"

    out = []
    def image(alias):
        assert alias == b"cd"
        return os.open(path, os.O_RDONLY), 1536, 42

    ledger = b.StreamLedger(io, lambda: 0, lambda *f: out.append(f), image)
    try:
        path.write_bytes(b"a" * 512 + b"b" * 1024)
        ledger.receive(21, 0, 1, 1, 2, b"\2\0cd")
        ledger.poll()
        assert out == [(22, 0, 1, 0, 0, struct.pack("<iQQ", 0, 1536, 42))]
        ledger.receive(24, 0, 1, 0, 1, b.WORD.pack(3))
        ledger.poll()
        assert out.pop() == (23, 0, 1, 1, 0, b"b" * 1024)
        for rid, n in enumerate((37, 0), 2):
            out.clear()
            path.write_bytes(bytes(2048))
            ledger.receive(21, 0, rid, 0, 4096, b"\1\0p")
            assert b.OPENED.unpack(out.pop()[-1]) == (0, 2048, path.stat().st_mtime_ns)
            path.write_bytes(bytes(n))
            ledger.poll()
            assert out == [(23, 0, rid, 0, 0, bytes(n))]
            assert ledger.end == n and not ledger.busy()
    finally:
        ledger.retire()


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        root.mkdir()
        fs = HostFS(root, allow_write=["/p", "/link"])
        try:
            operations(BulkIO(fs), root)
        finally:
            fs.close()


if __name__ == "__main__":
    main(lambda config: None, verify)
