"""期待の出所: LAN_BULK_DESIGN §2 と Cw の設計者決定。"""
import errno
import os
from pathlib import Path
import sys
import tempfile
from threading import Event, get_ident
from unittest.mock import patch
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import main
import host_bulk as b
from host_bulk_io import BulkIO
from serialfs_host import HostFS


def operations(io, root):
    def call(op, *args):
        return io.submit(op, *args).result(5)

    target = root / "data"
    fd, size = call("open", b"data", 1, 1, 0, 4)
    assert size == 4
    original = os.pwrite
    entered, release = Event(), Event()
    caller = get_ident()

    def partial(handle, data, offset):
        assert get_ident() != caller, "write blocked event loop"
        if data == b"abcd":
            entered.set()
            assert release.wait(5)
        return original(handle, data[:2], offset)

    with patch.object(os, "pwrite", partial):
        first = io.submit("pwrite", fd, 0, b"abcd")
        try:
            assert entered.wait(5) and not first.done()
            second = io.submit("pwrite", fd, 0, b"XY")
        finally:
            release.set()
        assert first.result(5) == 4, "short write lost"
        assert second.result(5) == 2
    assert target.read_bytes() == b"XYcd", "write order"
    with patch.object(os, "pwrite", side_effect=[1, OSError(errno.EIO, "write")]):
        assert call("pwrite", fd, 0, b"ab") == b.IO, "partial error lost"
    assert call("close", fd) == 0
    try:
        os.fstat(fd)
    except OSError as exc:
        assert exc.errno == errno.EBADF
    else:
        raise AssertionError("fd left open")

    fd, size = call("open", b"/data", 0, 3, 2, 99)
    assert size == 2 and call("pread", fd, 2, size) == b"cd", "read range"
    target.write_bytes(b"x")
    assert call("pread", fd, 2, size) == b.IO, "short read accepted"
    assert call("close", fd) == 0
    assert call("open", b"missing", 1, 2, 0, 0) < 0
    (root / "link").symlink_to(root.parent)
    assert call("open", b"link/out", 1, 1, 0, 1) < 0
    assert call("open", b"../out", 1, 1, 0, 1) < 0
    assert not (root.parent / "out").exists()


def transfer(io, root):
    sent = []

    def send(op, rid, body):
        sent.append((op, rid, body))
        return True

    ledger = b.BulkLedger(1, 1, b"peer", io, lambda: 0, send, lambda: None)

    def rx(op, body):
        assert ledger.receive(1, 1, b"peer", op, 1, 0, body) == 0
        while ledger.active and ledger.active.future:
            ledger.active.future.result(5)
            ledger.poll()

    frames = 4096
    expected = bytearray()
    rx(b.OPEN, b.OPEN_BODY.pack(1, 1, 3, 8, 0, frames * b.BLOCK, 4, 8) + b"data")
    assert sent[-1][0] == b.OPENED and b.OPENED_BODY.unpack(sent[-1][2])[0] == 0
    for f in range(frames):
        data = f.to_bytes(4, "little") * (b.BLOCK // 4)
        expected.extend(data)
        rx(b.DATA, b.DATA_BODY.pack(f // 8, f * b.BLOCK, b.BLOCK, f % 8, 8, data))
    rx(b.CLOSE, b.WORD.pack(0))
    assert sent[-1] == (b.CLOSED, 1, b.CLOSED_BODY.pack(0, len(expected)))
    actual = (root / "data").read_bytes()
    assert actual == expected and zlib.crc32(actual) == zlib.crc32(expected)


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        root.mkdir()
        fs = HostFS(root, allow_write=["/"])
        io = BulkIO(fs)
        try:
            operations(io, root)
            transfer(io, root)
        finally:
            io.shutdown()
            fs.close()


if __name__ == "__main__":
    main(lambda config: None, verify)
