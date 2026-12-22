"""期待の出所: LAN_BULK_DESIGN §2・縮め・欠けの補い 2〜5。"""
from concurrent.futures import Future
from pathlib import Path
import os
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags
from tools import host_bulk as b

FIX = Path("tests/support/fixtures")
MORE, WAIT, AGAIN, HOSTDOWN = 1, 2, -14, -18


class Pair:
    def __init__(self, proc):
        self.proc = proc
        self.now = 0
        self.queue = []
        self.host = b.BulkLedger(4, 7, b"peer", self, lambda: self.now, self.send)
        self.data = bytes(i % 251 for i in range(32768))
        self.error = {}
        self.saved = bytearray()

    def send(self, op, rid, body):
        self.queue.append((op, rid, body))
        return True

    def submit(self, op, *args):
        result = self.error.get(op, 0)
        if not result and op == "open":
            result = (23, args[-1])
        elif not result and op == "pread":
            _, off, size = args
            result = self.data[off-7:off-7+size]
        elif op == "pwrite":
            _, off, data = args
            assert off == 7 + len(self.saved)
            if not result or not self.saved:
                self.saved.extend(data)
                result = len(data)
        future = Future()
        future.set_result(result)
        return future

    def turn(self, frame=None, *, cmd="t", args=(0, 0, 0), refuse=0):
        body = b""
        if frame:
            op, rid, body = frame
            args = op, rid, len(body)
        self.proc.stdin.write(struct.pack("<6I", ord(cmd), self.now, refuse, *args) + body)
        self.proc.stdin.flush()
        out = []
        stream = self.proc.stdout
        while True:
            op, = struct.unpack("<I", stream.read(4))
            if not op:
                self.h, self.step, self.rc, self.done, self.rid, self.last = struct.unpack(
                    "<iiiIII", stream.read(24))
                self.buf = stream.read(self.done) if not self.rc else b""
                assert self.rc == 0 or self.done == 0xffffffff
                return out
            rid, length = struct.unpack("<II", stream.read(8))
            out.append((op, rid, stream.read(length)))
            assert op != 0xffffffff, "ACK during RX"

    def start(self, size, write=0):
        assert not self.turn(cmd="s", args=(write, 7, size)) and self.h >= 0
        out = self.turn()
        assert len(out) == 1 and out[0][0] == b.OPEN and self.step == MORE
        assert b.OPEN_BODY.unpack_from(out[0][2]) == (1, write, write, 32, 7, size, 1, 32 if write else 19)
        return out[0]

    def deliver(self, frame):
        self.host.receive(4, 7, b"peer", *frame)

    def read(self, size, loss=False):
        self.deliver(self.start(size))
        dropped = gap = closed = False
        for _ in range(150):
            self.now += 1000
            self.host.poll()
            frame = self.queue.pop(0) if self.queue else None
            if loss and frame and frame[0] == b.DATA and not dropped:
                dropped = True
                self.now += b.RTO
                continue
            for msg in self.turn(frame):
                if msg[0] == b.ACK:
                    base, bits, *_ = b.ACK_BODY.unpack(msg[2])
                    gap |= base == 0 and bits == 2
                closed |= msg[0] == b.CLOSE
                self.deliver(msg)
            if self.rc != AGAIN:
                break
        assert self.rc == 0 and self.done == size and self.buf == self.data[:size], self.rc
        assert closed == (size > 1024) and gap == loss

    def write(self, size, drop=None, error=None):
        if error:
            self.error[error] = -10
        self.deliver(self.start(size, 1))
        for _ in range(350):
            self.now += 1000
            self.host.poll()
            frame = self.queue.pop(0) if self.queue else None
            if drop == b.ACK and frame and frame[0] == drop and b.ACK_BODY.unpack(frame[2])[0]:
                frame = drop = None
            for msg in self.turn(frame):
                if msg[0] == drop:
                    drop = None
                else:
                    self.deliver(msg)
            if self.rc != AGAIN:
                break
        assert drop is None and self.rc == (-10 if error else 0), self.rc
        count = {"open": 0, "pwrite": 1024}.get(error, size)
        assert self.saved == self.data[:count]
        if error == "pwrite":
            assert b.CLOSED_BODY.unpack(self.host.entry.closed) == (-10, count)
        if not error:
            assert self.done == size

    def opened(self):
        self.deliver(self.start(1025))
        self.host.poll()
        reply, first, last = self.queue
        self.turn(reply)
        return reply, first, last

    def first_lost(self):
        size = 19 * 1024
        self.deliver(self.start(size))
        for _ in range(19):
            self.host.poll()
        reply, first, *tail = self.queue
        assert len(tail) == 18 and not self.turn(reply)
        self.queue.clear()
        for frame in tail:
            ack, = self.turn(frame)
            assert self.rc == AGAIN and ack[0] == b.ACK
            self.deliver(ack)
        self.now += b.RTO
        self.host.poll()
        probe, = self.queue
        assert probe[0] == b.PROBE
        self.queue.clear()
        self.deliver(self.turn(probe)[0])
        self.host.poll()
        assert self.queue == [first]
        ack, = self.turn(self.queue.pop())
        assert self.rc == AGAIN and b.ACK_BODY.unpack(ack[2])[:2] == (19, 0)
        self.deliver(ack)
        close, = self.turn()
        assert self.rc == AGAIN and close[0] == b.CLOSE
        self.deliver(close)
        self.host.poll()
        self.turn(self.queue.pop())
        assert self.rc == 0 and self.done == size and self.buf == self.data[:size]

    def refusal(self):
        reply, first, last = self.opened()
        self.turn(first)
        self.turn(reply)
        assert not self.turn(last, refuse=1) and self.step == WAIT
        ack, = self.turn()
        assert self.step == MORE and ack[0] == b.ACK and b.ACK_BODY.unpack(ack[2])[0] == 2
        # Lost final ACK. A received duplicate triggers another ACK before CLOSE.
        assert not self.turn(last, refuse=1) and self.step == WAIT
        retry, = self.turn()
        assert retry == ack and self.step == MORE
        assert self.turn()[0][0] == b.CLOSE

    def probe(self):
        _, first, last = self.opened()
        gap, = self.turn(last)
        self.deliver(gap)
        ack, = self.turn(first)
        assert b.ACK_BODY.unpack(ack[2])[0] == 2
        # Drop the final ACK and CLOSE. Host still sees a received, unsaved frame.
        assert self.turn()[0][0] == b.CLOSE
        self.now += b.RTO
        self.host.poll()
        probe = self.queue[-1]
        assert probe[0] == b.PROBE
        assert self.turn(probe) == [ack]
        self.deliver(ack)
        self.deliver(self.turn()[0])
        self.host.poll()
        self.turn(self.queue[-1])
        assert self.rc == 0 and self.done == 1025

    def silence(self, duplicate=False):
        _, first, _ = self.opened()
        if duplicate:
            self.turn(first)
        self.now = 990000
        self.turn(first if duplicate else None)
        assert self.rc == AGAIN
        self.now += 10000
        out = self.turn()
        assert self.rc == HOSTDOWN and (10, 1, b"") in out
        old = self.h
        self.turn(cmd="c")
        if duplicate:
            self.start(1)
            assert self.h != old
        else:
            for _ in range(500):
                self.now += 10000
                assert all(op not in (2, 9) for op, *_ in self.turn())

    def retry(self):
        self.turn(cmd="s", args=(0, 0xffffffff, 2))
        assert self.h == b.INVALID and self.rid == 1
        msg = self.start(1)
        self.now = b.RTO - 1
        assert not self.turn()
        self.now += 1
        assert self.turn() == [msg]
        self.turn(cmd="r")
        assert self.rc == b.STALE

    def read_failure(self):
        self.error["pread"] = -10
        self.deliver(self.start(1025))
        for msg in self.queue:
            self.turn(msg)
        assert self.rc == -10

    def close_retry(self):
        _, first, last = self.opened()
        self.turn(first)
        ack, = self.turn(last)
        self.deliver(ack)
        close, = self.turn()
        assert close[0] == b.CLOSE
        self.now += b.RTO - 1
        assert not self.turn()
        self.now += 1
        assert self.turn() == [close]

    def collision(self):
        self.turn(cmd="o")
        _, first, _ = self.opened()
        self.now = 10000
        self.turn(first)
        assert self.last == 0


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "pair"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                        *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", FIX / "lan_bulk_link_host.c", "-o", exe], check=True)

        def run(case, *args):
            with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                try:
                    case(Pair(proc), *args)
                    proc.stdin.close()
                    assert proc.wait() == 0
                except (AssertionError, ValueError, IndexError) as exc:
                    raise Failure(f"bulk link mismatch {case.__name__} {args}: {exc}") from exc

        for size in (0, 1, 1024, 1025, 32768):
            run(Pair.read, size)
        run(Pair.read, 1025, True)
        run(Pair.first_lost)
        run(Pair.refusal)
        run(Pair.probe)
        run(Pair.silence)
        run(Pair.silence, True)
        run(Pair.retry)
        run(Pair.read_failure)
        run(Pair.close_retry)
        run(Pair.collision)
        for size in (0, 1, 1024, 1025, 32768):
            run(Pair.write, size)
        run(Pair.write, 1025, b.DATA)
        run(Pair.write, 1, b.ACK)
        for error in ("open", "pwrite", "close"):
            run(Pair.write, 1025, None, error)


if __name__ == "__main__":
    main(lambda config: None, verify)
