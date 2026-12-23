"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。"""
from concurrent.futures import Future
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main
from tools import host_bulk as b


class Host:
    def __init__(self):
        self.calls = []
        self.sent = []
        self.now = 0
        self.rejected = set()
        self.fail_at = None
        self.close_status = 0
        self.open_error = 0
        self.ledger = b.BulkLedger(4, 7, b"peer", self, lambda: self.now,
                                   self.send)

    def send(self, op, rid, body):
        if op not in self.rejected:
            self.sent.append((op, rid, body))
            return True
        return False

    def submit(self, op, *args):
        self.calls.append((op, args))
        if op == "open":
            result = self.open_error or (23, args[-1])
        elif op == "pread":
            result = b'x' * args[-1]
        elif op == "pwrite":
            result = -7 if args[1] == self.fail_at else min(512, len(args[-1]))
        else:
            result = self.close_status
        future = Future()
        future.set_result(result)
        return future

    def rx(self, op, rid, body):
        return self.ledger.receive(4, 7, b"peer", op, rid, body)

    def start(self, size, direction=0, rid=1):
        body = b.OPEN_BODY.pack(1, direction, 3, 2, 10, size, 1, 3) + b'p'
        self.rx(b.OPEN, rid, body)
        return body


def vectors():
    rows = []
    for line in Path("tests/support/fixtures/lan_bulk_vectors.txt").read_text().splitlines():
        if not line or line.startswith(("#", "FS_")):
            continue
        wire = bytearray()
        for chunk in line.split()[2:]:
            value, _, count = chunk.partition("*")
            wire.extend(bytes.fromhex(value) * int(count or 1))
        rows.append(bytes(wire))
    x = 0x12345678
    samples = [
        (b.OPEN, b.OPEN_BODY.pack(1, 1, 3, 8, x, 0x1234, 1, 3) + b'a'),
        (b.OPENED, b.opened(0, x, 1, 8, 1, 3, b'b')),
        (b.DATA, b.DATA_BODY.pack(1, 0x2800, 1, 2, 3, b'c')),
        *((b.ACK, b.ACK_BODY.pack(base, 0x80000004, 4, base + 32, -2, x))
          for base in (0x1234, x)),
        (b.CLOSE, b.WORD.pack(1)), (b.CLOSED, b.CLOSED_BODY.pack(-2, x)),
        (b.PROBE, b.WORD.pack(x))]
    assert rows == [bytes([op]) + body for op, body in samples]


def replay():
    h = Host()
    for rid in range(1, 301):
        body = h.start(1024, rid=rid)
        reply = h.sent[-1]
        assert reply == (b.OPENED, rid, b.opened(0, rid, 1024, 2, 1, 3, b'x' * 1024))
        calls = len(h.calls)
        h.rx(b.OPEN, rid, body)
        assert h.sent[-1] == reply and len(h.calls) == calls, "replay repeated I/O"
    assert h.rx(b.OPEN, 299, body) == b.STALE
    h.close_status = -3
    body = h.start(0, rid=301)
    assert h.sent[-1][2] == b.opened(-3, 301, 0, 2, 1, 3)
    assert h.rx(b.OPEN, 301, body + b'x') == b.INVALID
    h.open_error = -7
    body = h.start(10, rid=302)
    h.rx(b.OPEN, 302, body)
    assert h.sent[-1][2] == b.opened(-7)


def write_path():
    h = Host()
    body = h.start(2049, 1)
    h.rx(b.OPEN, 1, body)
    assert sum(op == "open" for op, _ in h.calls) == 1, "replay repeated I/O"
    assert h.rx(b.PROBE, 1, b'') == b.INVALID
    assert h.rx(b.CLOSE, 1, b.WORD.pack(0)) == b.INVALID
    packets = [b.DATA_BODY.pack(f // 2, 10 + 1024 * f, size, f % 2,
                                2 if f < 2 else 1, bytes([f]) * size)
               for f, size in enumerate((1024, 1024, 1))]
    for f in (1, 1, 0, 2, 0):
        h.rx(b.DATA, 1, packets[f])
    writes = [(args[1], len(args[2])) for op, args in h.calls if op == "pwrite"]
    assert writes == [(10, 1024), (522, 512), (1034, 1024), (1546, 512), (2058, 1)], "short write lost"
    h.close_status = -7
    for _ in range(2):
        h.rx(b.CLOSE, 1, b.WORD.pack(0))
        assert h.sent[-1][2] == b.CLOSED_BODY.pack(-7, 2049), "close error lost"
    assert sum(op == "close" for op, _ in h.calls) == 1
    h = Host()
    h.start(2049, 1)
    h.fail_at = 522
    for f in (1, 0, 2):
        h.rx(b.DATA, 1, packets[f])
    assert b.ACK_BODY.unpack(h.sent[-1][2])[-2:] == (-7, 522)
    h.rx(b.CLOSE, 1, b.WORD.pack(1))
    assert h.sent[-1][2] == b.CLOSED_BODY.pack(-7, 512)


def read_path():
    h = Host()
    h.start(4096)
    for _ in range(2):
        h.ledger.poll()
    def offsets():
        return [b.DATA_BODY.unpack(body)[1] for op, _, body in h.sent if op == b.DATA]
    assert offsets() == [10, 1034, 2058]
    # host_agent.md「一括転送の送り方」: one pread fills the frames of a burst.
    assert [args[1:] for op, args in h.calls if op == "pread"] == [(10, 4096)], "read per frame"
    def ack(base, received, written, grant):
        return h.rx(b.ACK, 1, b.ACK_BODY.pack(base, received, written, grant, 0, 0))
    assert ack(0, 8, 0, 3) == b.INVALID
    assert ack(1, 1, 0, 4) == 0
    assert ack(0, 2, 0, 3) == 0
    h.ledger.poll()
    h.now = 199999
    h.ledger.poll()
    assert offsets()[-1] == 3082
    h.now += 1
    h.ledger.poll()
    assert h.sent[-1][0] == b.PROBE, "missing mixed-window probe"
    h.ledger.poll()
    assert offsets()[-1] == 2058, "wrong selective retransmit"
    ack(1, 7, 0, 4)
    h.ledger.poll()
    h.now += 200000
    h.ledger.poll()
    assert h.sent[-1][0] == b.PROBE
    h.now = 4999999
    h.ledger.poll()
    assert h.ledger.active.state == "ACTIVE"
    h.now += 1
    h.ledger.poll()
    assert h.ledger.active.status == b.TIMEOUT
    h = Host()
    h.rejected.add(b.DATA)
    h.start(1025)
    h.now = 999999
    h.ledger.poll()
    assert h.ledger.active.state == "ACTIVE"
    h.now += 1
    h.ledger.poll()
    assert h.ledger.active.status == b.TIMEOUT
    h = Host()
    h.start(1025)
    h.ledger.poll()
    for i in range(1, 6):
        h.now = i * 200000
        h.ledger.poll()
        h.ledger.poll()
    assert len(offsets()) == 12
    h.now += 200000
    h.ledger.poll()
    assert h.ledger.active.status == b.TIMEOUT
    h = Host()
    h.start(1025)
    h.ledger.poll()
    ack(2, 0, 0, 2)
    h.rx(b.CLOSE, 1, b.WORD.pack(0))
    assert h.sent[-1] == (b.CLOSED, 1, b.CLOSED_BODY.pack(0, 1025))


def read_failures():
    h = Host()
    h.rejected.add(b.OPENED)
    h.start(2049)
    h.now = 6_000_000
    h.ledger.poll()
    assert not h.sent and len(h.calls) == 1, "DATA before OPENED admission"
    h.rejected.clear()
    h.ledger.poll()
    assert [op for op, _, _ in h.sent] == [b.OPENED, b.DATA]
    h.ledger.poll()
    h.ledger.poll()
    h.rx(b.ACK, 1, b.ACK_BODY.pack(0, 1, 0, 3, 0, 0))
    h.rejected.add(b.PROBE)
    h.now += b.RTO
    sent = list(h.sent)
    h.ledger.poll()
    assert h.sent == sent
    h.rejected.clear()
    h.ledger.poll()
    assert h.sent[-1] == (b.PROBE, 1, b.WORD.pack(0))
    h.rx(b.ACK, 1, b.ACK_BODY.pack(1, 2, 2, 3, -7, 1034))
    close = Future()
    h.ledger.io.submit = lambda op, handle: close
    abort = b.WORD.pack(1)
    h.rx(b.CLOSE, 1, abort)
    late = b.ACK_BODY.pack(3, 0, 0, 3, 0, 0)
    for done in (False, True):
        if done:
            close.set_result(0)
            h.ledger.poll()
        sent = list(h.sent)
        assert h.rx(b.ACK, 1, late) == h.rx(b.DATA, 1, bytes(b.DATA_BODY.size)) == 0
        assert h.sent == sent
        h.rx(b.CLOSE, 1, abort)
        if done:
            expected = (b.CLOSED, 1, b.CLOSED_BODY.pack(-7, 1025))
            assert h.sent[-2:] == [expected, expected], "failure ACK lost written"


def deferred_io():
    h = Host()
    pending = []
    def submit(op, *args):
        future = Future()
        pending.append((op, args, future))
        return future
    h.ledger.io.submit = submit
    body = h.start(1024, 1)
    h.rx(b.OPEN, 1, body)
    assert [op for op, _, _ in pending] == ["open"] and not h.sent
    pending.pop()[2].set_result((23, 1024))
    h.ledger.poll()
    packet = b.DATA_BODY.pack(0, 10, 1024, 0, 1, b'x' * 1024)
    h.rx(b.DATA, 1, packet)
    h.rx(b.DATA, 1, packet)
    assert b.ACK_BODY.unpack(h.sent[-1][2])[:4] == (0, 1, 0, 1)
    assert len(pending) == 1 and pending[0][0] == "pwrite"
    assert h.ledger.receive(4, 8, b"peer", b.CLOSE, 1, b.WORD.pack(1)) == b.STALE
    h.ledger.retire()
    sent = list(h.sent)
    pending.pop()[2].set_result(512)
    h.ledger.poll()
    assert len(pending) == 1 and pending[0][0] == "close"
    pending.pop()[2].set_result(-7)
    h.ledger.poll()
    assert h.ledger.active is None and h.sent == sent
    assert h.rx(b.OPEN, 1, body) == b.STALE


def gaps():
    h = Host()
    h.start(1)
    h.ledger.release(1)
    h.ledger.release(99)
    assert h.ledger.high == 1, "release advanced high"
    body = h.start(4096, 1, rid=5)
    assert h.ledger.high == 5, "gap refused"
    assert h.rx(b.OPEN, 3, body) == b.STALE
    sent = list(h.sent)
    h.ledger.meta = lambda _: bytes(12)
    assert h.rx(b.OPEN, 6, body) == h.rx(b.FS_META, 7, b'') == b.BUSY
    assert h.sent == sent
    h.ledger.release(2)  # transfer id
    assert h.ledger.active
    close = Future()
    submit = h.submit
    h.submit = lambda op, *args: close
    h.ledger.release(5)
    h.ledger.release(5)
    assert h.ledger.active.future is close and h.ledger.high == 5
    close.set_result(0)
    h.ledger.poll()
    h.submit = submit
    assert h.rx(b.OPEN, 6, body) == 0 and h.ledger.high == 6


def verify(config):
    gaps()
    vectors()
    replay()
    write_path()
    read_path()
    read_failures()
    deferred_io()


if __name__ == "__main__":
    main(lambda config: None, verify)
