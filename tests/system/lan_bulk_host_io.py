"""期待の出所: LAN_BULK_DESIGN §2 と Cw の設計者決定。"""
import errno
import os
from pathlib import Path
import struct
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
from serialfs_host import ERR_ROFS, HostFS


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
    target.write_bytes(b"x" * 8192)
    fd, _ = call("open", b"data", 1, 3, 0, 0)
    assert target.stat().st_size == 0, "existing file not truncated"
    assert call("close", fd) == 0
    assert call("open", b"outside", 1, 1, 0, 1) == ERR_ROFS, "missing ROFS"
    (root / "link").symlink_to(root.parent)
    assert call("open", b"link/out", 1, 1, 0, 1) < 0
    assert call("open", b"../out", 1, 1, 0, 1) < 0
    assert not (root.parent / "out").exists()


def session(io):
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

    return ledger, sent, rx


def transfer(io, root):
    ledger, sent, rx = session(io)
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


def failed_write(io):
    ledger, sent, rx = session(io)
    rx(b.OPEN, b.OPEN_BODY.pack(1, 1, 3, 1, 0, 2 * b.BLOCK, 4, 1) + b"data")
    with patch.object(os, "pwrite", side_effect=[1, OSError(errno.EIO, "write")]):
        rx(b.DATA, b.DATA_BODY.pack(0, 0, b.BLOCK, 0, 1, bytes(b.BLOCK)))
    assert sent[-1] == (b.ACK, 1, b.ACK_BODY.pack(0, 1, 0, 1, b.IO, 0))
    rx(b.CLOSE, b.WORD.pack(1))
    assert sent[-1] == (b.CLOSED, 1, b.CLOSED_BODY.pack(b.IO, 0))


def manifest_read(io, root):
    for i in range(50):
        (root / f"manifest-entry-{i}").touch()
    prefix = b"/.os32-manifest/"
    descriptor = io.fs.read(prefix + b"new", 0, 32)[1]
    while True:
        _, _, state, token, size, error = struct.unpack("<4sHH16sIi", descriptor)
        assert not error and state in (0, 1)
        suffix = token.hex().encode()
        if state == 1:
            break
        descriptor = io.fs.read(prefix + b"status/" + suffix, 0, 32)[1]
    path = prefix + b"data/" + suffix
    offset = 17
    expected = b"".join(io.fs.read(path, pos, 256)[1]
                        for pos in range(offset, size, 256))
    assert len(expected) == size - offset > b.BLOCK
    ledger, sent, rx = session(io)
    with patch.object(io.worker, "submit", side_effect=AssertionError("virtual worker")):
        rx(b.OPEN, b.OPEN_BODY.pack(1, 0, 0, 1, offset, size, len(path), 1) + path)
        actual = bytearray()
        frames = (len(expected) + b.BLOCK - 1) // b.BLOCK
        for frame in range(frames):
            op, _, body = sent[-1]
            assert op == b.DATA
            _, pos, count, _, _, data = b.DATA_BODY.unpack(body)
            assert pos == offset + len(actual)
            actual.extend(data[:count])
            rx(b.ACK, b.ACK_BODY.pack(frame + 1, 0, 0,
                                      min(frame + 2, frames), 0, 0))
            # ACK merges credit. Poll the event loop to send the next frame.
            ledger.poll()
        rx(b.CLOSE, b.WORD.pack(0))
    assert actual == expected and sent[-1][0] == b.CLOSED
    sequence = io.fs.manifest.sequence
    assert io.submit("open", prefix + b"new", 0, 0, 1, 32).result() == b.INVALID, \
        "virtual new offset started a job"
    assert io.fs.manifest.sequence == sequence, "virtual new offset started a job"


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp) / "root"
        root.mkdir()
        fs = HostFS(root, allow_write=["/data", "/link"])
        io = BulkIO(fs)
        try:
            manifest_read(io, root)
            operations(io, root)
            failed_write(io)
            transfer(io, root)
        finally:
            io.shutdown()
            fs.close()


if __name__ == "__main__":
    main(lambda config: None, verify)
