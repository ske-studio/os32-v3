"""LAN_STREAM_DESIGN §2-4. Real StreamLedger and guest dispatch."""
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
        self.host = b.StreamLedger(self, lambda: self.now / 1000000, self.send)
        self.saved = bytearray(i % 251 for i in range(32768))
        self.trunc = 0
        self.fail_at = None
        self.read_error = False
        self.opens = []

    def send(self, *frame):
        self.queue.append(frame)

    def open(self, path, kind, flags, off, image):
        assert path == b"x"
        self.opens.append((kind, flags, off))
        if flags & b.TRUNC:
            self.trunc += 1
            self.saved.clear()
        return self.saved, len(self.saved), 123

    def read(self, src, off, size):
        if self.read_error:
            return -1
        return bytes(src[off:off+size])

    def write(self, src, off, data):
        if off == self.fail_at:
            return -1
        assert off <= len(src)
        src[off:off+len(data)] = data
        return len(data)

    def turn(self, frame=None, cmd="t", args=(0, 0, 0), refuse=0):
        body = b""
        if frame:
            op, flags, rid, seq, ack, data = frame
            args = op, rid, len(data)
            body = struct.pack("<3I", flags, seq, ack) + data
        self.proc.stdin.write(struct.pack("<6I", ord(cmd), self.now, refuse, *args) + body)
        self.proc.stdin.flush()
        out = []
        stream = self.proc.stdout
        while True:
            op, rid, length, flags, seq, ack = struct.unpack("<Ii4I", stream.read(24))
            if not op:
                self.rc, self.done, self.rid, self.step, self.grant = rid, length, flags, seq, ack
                self.buf = stream.read(length)
                return out
            out.append((op, flags, rid, seq, ack, stream.read(length)))

    def run(self, write, target=None, action=None, size=32768):
        kind = b.FILE_W if write else b.FILE_R
        self.turn(cmd="s", args=(kind, 0, size), refuse=int(write))
        late = []
        hits = 0

        def route(frame, deliver):
            nonlocal hits
            op, flags, rid, seq, ack, data = frame
            key = op
            if op == b.S_OPENED and b.OPENED.unpack(data)[0]:
                key = "error"
            if op == b.S_DATA and flags:
                key = "push"
            if op == b.S_WANT and flags:
                key = "restart"
            if target == "restart" and op == b.S_DATA and not seq and not hits:
                return
            if key == target and hits < (2 if action == "twice" else 1):
                hits += 1
                if action in ("lost", "twice"):
                    return
                if action == "duplicate":
                    deliver(frame)
                if action == "late":
                    late.append((frame, deliver))
                    return
            deliver(frame)

        def receive(frame):
            self.host.receive(*frame)

        for _ in range(1500):
            self.now += 1000
            self.host.poll()
            incoming = []
            if self.queue:
                route(self.queue.pop(0), incoming.append)
            for msg in self.turn(incoming[0] if incoming else None):
                route(msg, receive)
            if len(incoming) > 1:
                self.queue.insert(0, incoming[1])
            if self.rc != AGAIN:
                break
        assert not target or hits, (target, action)
        if self.read_error:
            assert self.rc == -1
        elif self.fail_at is not None:
            assert self.rc == -1 and len(self.saved) == self.fail_at, self.rc
        else:
            assert self.rc == 0 and self.done == size, (self.rc, self.done)
            assert self.saved == bytes(i % 251 for i in range(size))
            assert self.buf == self.saved
        assert self.trunc == int(write)
        self.turn(cmd="c")
        if late:
            self.turn(cmd="s", args=(b.FILE_R if write else b.FILE_W, 0, 1))
            receive(self.turn()[0])
            for frame, deliver in late:
                if deliver == receive:
                    receive(frame)
                else:
                    self.turn(frame)
                assert self.rc == AGAIN and self.host.cur == self.rid

    def expiry(self, write):
        self.turn(cmd="s", args=(b.FILE_W if write else b.FILE_R, 0, 32768), refuse=int(write))
        self.host.receive(*self.turn()[0])
        initial = self.queue.pop()
        if write:
            self.host.receive(*self.turn(initial)[0])
            self.now += 5000000
            self.host.receive(*self.turn()[0])
        else:
            self.turn(initial)
            self.host.poll(4)
            self.now += 5000000
            while self.queue and self.queue[0][0] == b.S_DATA:
                for msg in self.turn(self.queue.pop(0)):
                    self.host.receive(*msg)
        stale = self.queue.pop(0)
        assert b.OPENED.unpack(stale[-1])[0] == b.STALE
        reopen = self.turn(stale)[0]
        assert reopen[0] == b.S_OPEN and reopen[3] == (0 if write else 4096)
        assert reopen[-1][1] == 0
        self.host.receive(*reopen)
        assert self.trunc == int(write)
        for _ in range(90):
            self.host.poll()
            for msg in self.turn(self.queue.pop(0) if self.queue else None):
                self.host.receive(*msg)
            if self.rc != AGAIN:
                break
        assert not self.rc and self.done == 32768 and self.buf == self.saved

    def silence(self, write):
        """§2-4 R9・W6: the same S_OPEN at 30 ms doubling, HOSTDOWN at 930 ms."""
        self.turn(cmd="s", args=(b.FILE_W if write else b.FILE_R, 0, 1), refuse=int(write))
        start, sent = self.now, []
        while self.rc == AGAIN and self.now - start < 2000000:
            sent += [(self.now - start, frame[2]) for frame in self.turn() if frame[0] == b.S_OPEN]
            if self.rc == AGAIN:
                self.now += 1000
        assert self.rc == HOSTDOWN and self.now - start == 930000, (self.rc, self.now - start)
        assert [at for at, _ in sent] == [0, 30000, 90000, 210000, 450000], sent
        assert len({rid for _, rid in sent}) == 1, sent

    def prefetch(self, reset):
        self.turn(cmd="s", args=(b.FILE_R, 0, 1))
        self.host.receive(*self.turn()[0])
        self.turn(self.queue.pop(0))
        self.host.poll(4)
        self.turn(self.queue.pop(0))
        assert not self.rc and self.done == 1
        self.turn(cmd="c")
        if reset:
            self.turn(cmd="i")
            self.turn(cmd="s", args=(b.FILE_R, 1, 3))
            frame = self.turn()[0]
            assert frame[0] == b.S_OPEN and frame[3] == 1
            return
        self.turn(cmd="s", args=(b.FILE_R, 1, 4095))
        for _ in range(3):
            outgoing = self.turn(self.queue.pop(0))
        assert not self.rc and self.done == 4095
        self.turn(cmd="c")
        self.host.poll(1)
        self.turn(self.queue.pop(0))
        self.now += 5000000
        self.host.receive(*outgoing[0])
        self.turn(cmd="s", args=(b.FILE_R, 4096, 3))
        assert not self.rc and self.buf == self.saved[4096:4099]
        stale = self.queue.pop(0)
        assert b.OPENED.unpack(stale[-1])[0] == b.STALE
        frame = self.turn(stale)[0]
        assert frame[0] == b.S_OPEN and frame[3] == 4099
        self.host.receive(*frame)
        self.turn(self.queue.pop(0))
        assert not self.rc and self.done == 3 and self.buf == self.saved[4096:4099]

    def delayed_ack(self):
        self.turn(cmd="s", args=(b.FILE_W, 0, 8192))
        self.host.receive(*self.turn()[0])
        frame = self.queue.pop()
        for _ in range(4):
            self.host.receive(*self.turn(frame)[0])
            frame = None
        ack = self.queue.pop()
        assert ack[4] == 4096
        self.now += 30000
        assert self.turn()[0][3] == 0
        data = self.turn(ack)[0]
        assert data[0] == b.S_DATA and data[3] == 4096

    def continuation(self):
        self.run(True, size=17)
        self.turn(cmd="s", args=(b.FILE_W, 17, 1025))
        first = self.turn(refuse=1)
        assert not first and self.step == WAIT
        self.now += 5000000
        self.host.receive(*self.turn()[0])
        reopened = self.turn(self.queue.pop(0))[0]
        assert reopened[0] == b.S_OPEN and reopened[3] == 17 and reopened[-1][1] == 0
        self.host.receive(*reopened)
        for _ in range(6):
            for frame in self.turn(self.queue.pop(0) if self.queue else None):
                self.host.receive(*frame)
            if self.rc == 0:
                break
        assert self.done == 1025 and self.trunc == 1 and len(self.saved) == 1042
        self.turn(cmd="c")
        self.turn(cmd="s", args=(b.FILE_W, 0, 1))
        assert self.turn()[0][0] == b.S_OPEN
        self.turn(cmd="r")
        assert self.rc == HOSTDOWN


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "pair"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                        *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        FIX / "lan_bulk_link_host.c", "-o", exe], check=True)

        def check(write, target=None, action=None, size=32768):
            with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                try:
                    pair = Pair(proc)
                    if target == "error":
                        if write:
                            pair.fail_at = 1024
                        else:
                            pair.read_error = True
                    if target in ("prefetch", "init"):
                        pair.prefetch(target == "init")
                    elif target == "ack":
                        pair.delayed_ack()
                    elif target == "expiry":
                        pair.expiry(write)
                    elif target == "silence":
                        pair.silence(write)
                    elif target == "continue":
                        pair.continuation()
                    else:
                        if not write:
                            del pair.saved[size:]
                        pair.run(write, target, action, size)
                except (AssertionError, IndexError) as exc:
                    raise Failure(f"bulk link mismatch {write} {target} {action}: {exc}") from exc

        for write in (False, True):
            check(write, "expiry")
            check(write, "silence")
            for action in ("lost", "duplicate", "late"):
                check(write, "error", action)
            check(write, b.S_WANT, "lost", 1 if write else 17408)
            if not write:
                check(False, b.S_DATA, "lost", 1024)
            for size in (0, 1, 1024, 17408):
                check(write, size=size)
            for target in (b.S_OPEN, b.S_OPENED, b.S_DATA, b.S_WANT, "restart",
                           "push" if write else None):
                if target:
                    for action in ("lost", "duplicate", "late"):
                        check(write, target, action)
            check(write, b.S_DATA, "twice")
        check(True, "continue")
        check(False, "prefetch")
        check(False, "init")
        check(True, "ack")


if __name__ == "__main__":
    main(lambda config: None, verify)
