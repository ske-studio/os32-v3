"""LAN_STREAM_DESIGN §2-4. Drive lost replies by repeating the guest frame."""
from pathlib import Path
import sys
from unittest.mock import Mock

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import main
import host_bulk as b


def verify(config):
    now = 0
    out = []
    io = Mock()
    ledger = b.StreamLedger(io, lambda: now, lambda *frame: out.append(frame))
    rx = ledger.receive
    io.open.return_value = (b"file", 0, 0)
    io.write.return_value = 1
    write = (21, 0, 2, 7, 0, b"\3\1p")
    rx(*write)
    opened = (22, 0, 2, 0, 16391, b.OPENED.pack(0, 0, 0))
    assert out.pop() == opened

    def data(pos, push=0):
        rx(23, push, 2, pos, 0, b"x")

    def want(pos, restart=0):
        assert out.pop() == (24, restart, 2, 0, pos, b.WORD.pack(pos + 16384))

    data(7)
    rx(*write)
    assert io.open.call_count == 1, "TRUNC replay"
    assert out.pop() == opened
    data(9)
    data(10)
    want(8, 1)
    assert not out
    data(8)
    data(10)
    want(9, 1)
    data(9)
    data(10)
    want(11)
    data(11, 1)
    want(12)
    data(11, 1)  # lost final WANT
    want(12)
    assert [c.args[1] for c in io.write.call_args_list] == list(range(7, 12))
    io.write.return_value = -4
    for _ in range(2):
        data(12, 1)
        assert out.pop() == (22, 0, 2, 0, 0, b.OPENED.pack(-4, 0, 0))
    rx(*write)
    assert out.pop()[-1] == b.OPENED.pack(-4, 0, 0)
    assert io.write.call_count == 6

    content = bytes(range(17)) * 1024
    io.open.return_value = (content, len(content), 123)
    io.read.side_effect = lambda src, pos, n: src[pos:pos+n]
    read = (21, 0, 4, 0, 1023, b"\1\0p")
    rx(*read)
    assert out.pop() == (22, 0, 4, 0, 0, b.OPENED.pack(0, len(content), 123))
    ledger.poll()
    assert not ledger.busy() and not out, "grant exceeded"
    rx(*write)
    data(12)
    rx(24, 1, 2, 0, 0, b.WORD.pack(65536))
    assert not out and not ledger.busy() and io.open.call_count == 2

    def grant(pos, limit, restart=0):
        rx(24, restart, 4, 0, pos, b.WORD.pack(limit))

    grant(0, 16384)
    grant(0, 4096)
    ledger.poll()
    assert len(out) == 8
    ledger.poll()
    assert len(out) == 16 and not ledger.busy()
    assert b"".join(f[-1] for f in out) == content[:16384]
    out.clear()
    rx(*read)  # OPENED lost, initial data ignored
    out.pop()
    ledger.poll(1)
    assert out.pop() == (23, 0, 4, 0, 0, content[:1024])
    for _ in range(2):
        grant(15360, len(content), 1)
        ledger.poll()
        assert [f[3] for f in out] == [15360, 16384]
        out.clear()
    now = 5
    grant(0, 1024, 1)
    assert out.pop()[-1] == b.OPENED.pack(-11, 0, 0)
    rx(*read)
    assert out.pop()[-1] == b.OPENED.pack(-11, 0, 0)
    ledger.retire()
    assert ledger.cur == 0
    for rid, size, pos in [(1, 0, 0), (2, 7, 7), (3, 7, 9)]:
        io.open.return_value = (b"example", size, 0)
        rx(21, 0, rid, pos, 2048, b"\1\0p")
        ledger.poll()
        assert out.pop()[-1] == b.OPENED.pack(0, size, 0) and not out
    now += 5
    ledger.poll()
    assert ledger.src is None and ledger.cur == 3
    io.open.return_value = -2
    for _ in range(2):
        rx(21, 0, 4, 0, 1024, b"\1\0missing")
        assert out.pop()[-1] == b.OPENED.pack(-2, 0, 0)
    io.open.return_value = (content, len(content), 0)
    io.read.side_effect = None
    io.read.return_value = -1
    rx(21, 0, 5, 0, 1024, b"\1\0p")
    ledger.poll()
    assert out.pop()[-1] == b.OPENED.pack(-1, 0, 0)
    rx(24, 1, 5, 0, 0, b.WORD.pack(1024))
    assert out.pop()[-1] == b.OPENED.pack(-1, 0, 0)


if __name__ == "__main__":
    main(lambda config: None, verify)
