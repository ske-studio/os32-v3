"""LAN_BULK_DESIGN §2, 縮め §2 F and 補い 4. In-memory Ethernet peer."""
import os
from pathlib import Path
import select
import struct
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import main
import host_agent as h
import host_bulk as b
from host_image import SFS_T_BOPEN, SFS_T_BREAD
import serialfs_host as sfs

READY = b"RSH READY " + b"a" * 32 + b" cui 1 none idle"
META = struct.pack("<BBHIIH", 1, 1, 0, 0, 0, 1) + b"p"


def request(size, write=0):
    return b.OPEN_BODY.pack(1, write, 3 if write else 0, 2, 0, size, 1, 3) + b"p"


class Peer:
    def __init__(self, root):
        self.agent = h.HostAgent(b"host00", quiet=True, file_root=root, allow_write=["/"])
        self.out = h.ListSink()
        self.sess = 0
        self.epoch = 0
        self.connect()

    def send(self, op, rid, body=b"", flags=0, seq=0, ack=0):
        hdr = h.hdr_pack(op, flags, self.epoch, seq, ack, len(body), rid, self.sess)
        frame = self.agent.mac + b"peer00" + struct.pack(">H", h.LINK_ETHERTYPE) + hdr + body
        self.agent.handle(frame, self.out)

    def connect(self):
        self.epoch += 1
        self.send(h.OP_HELLO, 0, flags=h.HS_SYN, seq=17)
        _, _, _, _, nonce, _, _, self.sess = h.hdr_unpack(self.out.frames.pop()[14:])
        self.send(h.OP_HELLO, 0, flags=h.HS_CONFIRM, seq=17, ack=nonce)
        assert self.agent.established and self.agent.epoch == self.epoch
        self.out.frames.clear()

    def take(self, op, rid, match=lambda body: True):
        end = time.monotonic() + 3
        while time.monotonic() < end:
            for i, frame in enumerate(self.out.frames):
                code, _, epoch, _, _, length, key, sess = h.hdr_unpack(frame[14:])
                body = frame[34:34 + length]
                assert (epoch, sess) == (self.epoch, self.sess)
                if (code, key) == (op, rid) and match(body):
                    self.out.frames.pop(i)
                    return body
            a = self.agent
            if a.bulk_io:
                sock = a.bulk_io.ready
                if select.select([sock], [], [], a.bulk_timeout())[0]:
                    os.read(sock, 4096)
            a.tick(self.out)
        raise AssertionError(("missing frame", op, rid))

    def release(self, rid):
        start = len(self.out.frames)
        self.send(h.OP_RELEASE, rid)
        assert [h.hdr_unpack(f[14:])[:2] for f in self.out.frames[start:]] == [
            (h.OP_ACK, h.F_RELACK)], "missing RELACK"

    def ready(self, rid):
        self.send(h.OP_REQUEST, rid, READY)
        assert struct.unpack("<HI", self.take(h.OP_RESPONSE, rid))[0] == 200
        self.release(rid)

    def open(self, rid, size, write=0):
        self.send(b.OPEN, rid, request(size, write))
        reply = self.take(b.OPENED, rid)
        status, ident, actual, _, mode, slots, _, _ = b.OPENED_BODY.unpack_from(reply)
        assert (status, actual, mode, slots) == (0, size, 0, 3)
        return ident

    def close(self, ident, size):
        for _ in range(2):
            self.send(b.CLOSE, ident, b.WORD.pack(0))
            assert self.take(b.CLOSED, ident) == b.CLOSED_BODY.pack(0, size)


def transfer(p, root):
    a = p.agent
    data = b"a" * 1024 + b"b" * 1024 + b"end"
    for op, body in ((b.OPENED, b.opened(0)), (b.OPEN, request(1)[:-1]),
                     (b.PROBE, b""), (b.CLOSED, bytes(8)), (b.FS_RESULT, bytes(12))):
        p.send(op, 1, body)
    p.send(b.OPEN, 1, request(1), ack=1)
    assert a.counts["dropped"] == 6 and a.bulk is None
    ident = p.open(1, len(data), 1)
    assert a.bulk_io.fs is a.sfs_link.fs
    p.send(h.OP_WINDOW, 0, struct.pack("<H", 2))
    p.send(b.PROBE, ident, b.WORD.pack(0))
    p.ready(2)
    a.tick(p.out)
    assert p.out.frames[-2][14] == h.OP_NOTIFY and p.out.frames[-1][14] == b.ACK
    assert p.take(h.OP_NOTIFY, 0)
    assert b.ACK_BODY.unpack(p.take(b.ACK, ident))[:4] == (0, 0, 0, 3)
    hello = sfs.encode(sfs.T_HELLO, 0, 0, struct.pack("<HHI", 1, sfs.MAX_PAYLOAD, 7))
    p.send(h.OP_REQUEST, 3, b"SFS CALL %d" % len(hello))
    p.send(h.OP_WDATA, 3, hello, seq=1)
    status, length = struct.unpack("<HI", p.take(h.OP_RESPONSE, 3))
    assert status == 200 and length
    p.release(3)
    # Keep the gap at frame 0 until 1 (duplicated) and 2 have arrived.
    for f in (1, 1, 2, 0):
        part = data[f*1024:(f+1)*1024]
        p.send(b.DATA, ident, b.DATA_BODY.pack(f//2, f*1024, len(part), f%2,
                                               2 if f < 2 else 1, part))
    p.take(b.ACK, ident, lambda body: b.ACK_BODY.unpack(body)[0] == 3)
    p.close(ident, len(data))
    assert (root / "p").read_bytes() == data
    p.release(1)
    p.ready(4)
    assert all(e["st"] != "HOLE" for e in a.ledger.values()), "release left hole"
    p.send(b.FS_META, 5, META)
    assert b.RESULT_BODY.unpack_from(p.take(b.FS_RESULT, 5)) == (0, 0, 1, 0)
    p.release(5)
    ident = p.open(6, len(data))
    # host_agent.md「一括転送の送り方」: one turn offers the granted frames, not one.
    if not any(f[14] == b.DATA for f in p.out.frames):  # the read can finish inside open
        if a.bulk.active.future is None:
            a.tick(p.out)
        a.bulk.active.future.result()
        a.tick(p.out)
    assert sum(f[14] == b.DATA for f in p.out.frames) == 3, "one frame per turn"
    frames = [p.take(b.DATA, ident) for _ in range(3)]
    p.send(b.ACK, ident, b.ACK_BODY.pack(1, 2, 0, 3, 0, 0))
    assert p.take(b.DATA, ident) == frames[1]
    decoded = map(b.DATA_BODY.unpack, frames)
    assert b"".join(payload[:length] for _, _, length, _, _, payload in decoded) == data
    p.send(b.ACK, ident, b.ACK_BODY.pack(3, 0, 0, 3, 0, 0))
    p.close(ident, len(data))
    p.release(6)
    p.send(b.OPEN, 7, request(3))
    inline = p.take(b.OPENED, 7)
    assert b.OPENED_BODY.unpack_from(inline)[4] == 1 and inline[20:] == data[:3]
    p.send(b.OPEN, 7, request(3))
    assert p.take(b.OPENED, 7) == inline
    p.release(7)
    p.ready(8)
    p.open(9, len(data))
    p.release(9)
    assert not a.bulk.active or a.bulk.active.closing, "release ignored by bulk"
    if a.bulk.active:
        p.take(b.CLOSED, a.bulk.active.ident)
    p.open(10, len(data))
    old = a.bulk
    p.connect()
    assert old.retired, "old ledger live"
    assert p.sess == old.session[0]
    p.open(100, len(data))
    end = time.monotonic() + 3
    while old.active and time.monotonic() < end:
        a.tick(p.out)
        time.sleep(0.001)
    assert not old.active
    high = a.high_water
    p.send(b.ACK, 321, bytes(24))
    assert a.high_water == high, "transfer id in request ledger"
    return a.bulk.active.handle


def disconnect(a):
    # EOF on a pipe exercises the stream disconnect path without a listener.
    read_fd, write_fd = os.pipe()
    os.close(write_fd)
    with os.fdopen(read_fd, "rb") as pipe:
        stream = h.FrameStream(SimpleNamespace(fileno=pipe.fileno, recv=pipe.read, close=pipe.close))
        a.operator_socket = SimpleNamespace(fileno_list=lambda: [])
        args = SimpleNamespace(pcap=None, mac="host00", once=True)
        with patch.object(h, "wait_for_stream", return_value=stream):
            assert h.serve(args, a) == 0
    assert not a.established


def sfs_reconnect(root):
    image = root / "install.iso"
    data = b"x" * 512
    image.write_bytes(data)
    p = Peer(str(root))
    a = p.agent
    a.iso = str(image)

    def call(op, sid, seq, body):
        reply = a._sfs_backend().call(sfs.encode(op, sid, seq, body), a.peer)
        return sfs.try_frame(reply, 0, sfs.LAN_MAX_PAYLOAD)[2]

    try:
        hello = call(sfs.T_HELLO, 0, 0, struct.pack("<HHI", 1, sfs.LAN_MAX_PAYLOAD, 7))
        opened = call(SFS_T_BOPEN, hello.sid, 1, b"install")
        status, handle, _, _ = struct.unpack("<iIQQ", opened.payload)
        assert status == 0
        disconnect(a)
        p.connect()
        reply = call(SFS_T_BREAD, hello.sid, 2, struct.pack("<IIH", handle, 0, 1))
        assert reply.payload == bytes(4) + data, (
            "SFS handle lost on disconnect", struct.unpack_from("<i", reply.payload)[0])
    finally:
        a.close_files()


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        sfs_reconnect(Path(tmp))
        before = set(threading.enumerate())
        p = Peer(tmp)
        try:
            fd = transfer(p, Path(tmp))
            cache = p.agent.sfs_link.server.cache_resp
            disconnect(p.agent)
            try:
                os.fstat(fd)
            except OSError:
                pass
            else:
                raise AssertionError("read fd left open")
            p.connect()
            ident = p.open(1, 2051)
            assert cache and p.agent.sfs_link.server.cache_resp == cache
            p.release(1)
            p.take(b.CLOSED, ident)
            ident = p.open(2, 3072, 1)
            fd = p.agent.bulk.active.handle
            part = b"w" * 1024
            p.send(b.DATA, ident, b.DATA_BODY.pack(0, 0, 1024, 0, 2, part))
            p.take(b.ACK, ident, lambda body: b.ACK_BODY.unpack(body)[0] == 1)
            p.send(b.DATA, ident, b.DATA_BODY.pack(1, 2048, 1024, 0, 1, part))
            worker = p.agent.bulk_io
            disconnect(p.agent)
            assert p.agent.bulk_io is worker
            assert (Path(tmp) / "p").read_bytes() == part
            try:
                os.fstat(fd)
            except OSError:
                pass
            else:
                raise AssertionError("write fd left open")
        finally:
            p.agent.close_files()
        assert p.agent.bulk_io is None
        assert not set(threading.enumerate()) - before
        for root in (None, str(Path(tmp) / "missing")):
            p = Peer(root)
            p.send(b.OPEN, 1, request(12))
            assert p.take(b.OPENED, 1) == b.opened(-10)
            p.send(b.FS_META, 2, META)
            assert p.take(b.FS_RESULT, 2) == b.RESULT_BODY.pack(-10, 0, 0, 0)
            p.ready(3)


if __name__ == "__main__":
    main(lambda config: None, verify)
