"""LAN_STREAM_DESIGN §2 and §6. In-memory Ethernet peer."""
import os
from pathlib import Path
import struct
import sys
import tempfile
import time
from types import SimpleNamespace
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "tools"), str(ROOT)]
from tests.support.media import main
import host_agent as h
import host_bulk as b
import serialfs_host as sfs

READY = b"RSH READY " + b"a" * 32 + b" cui 1 none idle"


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
            self.agent.tick(self.out)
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

    def read(self, rid, name):
        self.send(b.S_OPEN, rid, b"\1\0" + name, ack=16384)
        status, size, _ = b.OPENED.unpack(self.take(b.S_OPENED, rid))
        assert status == 0 and size <= 16384
        data = bytearray()
        while len(data) < size:
            data.extend(self.take(b.S_DATA, rid))
        assert len(data) == size
        return bytes(data)


def transfer(p, root):
    a = p.agent
    for op in range(12, 21):
        p.send(op, 1, bytes(4))
    for op, n in [(21, 2), (21, 258), (22, 20), (23, 1025), (24, 3)]:
        p.send(op, 1, bytes(n))
    assert a.counts["dropped"] == 14 and a.bulk is None
    p.send(21, 1, b"\3\1p")
    p.send(h.OP_WINDOW, 0, struct.pack("<H", 2))
    p.ready(1)
    a.tick(p.out)
    assert [f[14] for f in p.out.frames[-2:]] == [h.OP_NOTIFY, 22]
    p.take(h.OP_NOTIFY, 0)
    assert b.OPENED.unpack(p.take(22, 1))[:2] == (0, 0)
    assert a.bulk.io.fs is a.sfs_link.fs
    hello = sfs.encode(sfs.T_HELLO, 0, 0, struct.pack("<HHI", 1, sfs.MAX_PAYLOAD, 7))
    p.send(h.OP_REQUEST, 3, b"SFS CALL %d" % len(hello))
    p.send(h.OP_WDATA, 3, hello, seq=1)
    status, length = struct.unpack("<HI", p.take(h.OP_RESPONSE, 3))
    assert status == 200 and length
    p.release(3)
    data = bytes(range(256)) * 40 + b"end"
    for pos in range(0, len(data), 1024):
        p.send(23, 1, data[pos:pos+1024], flags=int(pos == 10240), seq=pos)
    a.tick(p.out)
    assert [h.hdr_unpack(f[14:])[4] for f in p.out.frames if f[14] == 24] == [
        4096, 8192, len(data)]
    assert (root / "p").read_bytes() == data
    high = a.high_water
    p.send(21, 100, b"\1\0p", ack=8192)
    assert a.bulk_timeout() == 0
    a.tick(p.out)
    assert a.bulk_timeout() == h.TICK_INTERVAL
    assert sum(f[14] == 23 for f in p.out.frames) == 8
    p.take(22, 100)
    p.send(24, 100, struct.pack("<I", len(data)), ack=8192)
    assert b"".join(p.take(23, 100) for _ in range(11)) == data
    assert a.high_water == high
    old = a.bulk
    p.connect()
    assert old.src is None and not old.cur, "old ledger live"
    assert p.read(1, b"p") == data
    return a.bulk.src


def manifest(p):
    prefix = b"/.os32-manifest/"
    descriptor = p.read(2, prefix + b"new")
    jobs = p.agent.sfs_link.fs.manifest
    assert descriptor == p.read(2, prefix + b"new")
    assert jobs.sequence == 1
    _, _, _, token, _, _ = struct.unpack("<4sHH16sIi", descriptor)
    suffix = token.hex().encode()
    rid = 3
    while True:
        descriptor = p.read(rid, prefix + b"status/" + suffix)
        _, _, state, _, size, error = struct.unpack("<4sHH16sIi", descriptor)
        assert not error and state in (0, 1)
        rid += 1
        if state:
            break
    path = prefix + b"data/" + suffix
    data = p.read(rid, path)
    assert size == len(data) > 0
    assert data == jobs.read(path, 0, size)[1]
    p.send(21, rid + 1, b"\1\0" + prefix + b"new", seq=1)
    assert b.OPENED.unpack(p.take(22, rid + 1))[0] == sfs.ERR_INVAL
    assert jobs.sequence == 1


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
        for _ in range(2):
            assert call(0x30, hello.sid, 1, b"install").payload == struct.pack("<i", sfs.ERR_INVAL)
            p.send(b.S_OPEN, 1, bytes([b.IMAGE_R, 0]) + b"install", ack=2)
            assert b.OPENED.unpack(p.take(b.S_OPENED, 1)) == (0, 512, image.stat().st_mtime_ns)
            assert p.take(b.S_DATA, 1) == data
            disconnect(a)
            p.connect()
    finally:
        a.close_files()


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        sfs_reconnect(Path(tmp))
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
            assert p.agent.sfs_link.fs.root_fd >= 0, "SFS root lost on disconnect"
            assert cache and p.agent.sfs_link.server.cache_resp == cache
            manifest(p)
        finally:
            p.agent.close_files()
        for root in (None, str(Path(tmp) / "missing")):
            p = Peer(root)
            p.send(21, 1, b"\1\0p")
            assert b.OPENED.unpack(p.take(22, 1))[0] == -10
            p.ready(1)
            p.agent.close_files()


if __name__ == "__main__":
    main(lambda config: None, verify)
