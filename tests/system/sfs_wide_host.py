"""SerialFS metadata and LAN streams on a sparse file."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
import serialfs_host as sfs
from host_bulk_io import BulkIO
from tests.system.lan_bulk_vfs import build_guest
from tests.system.lan_bulk_link import Pair
from tests.support.media import main, Failure

TOP = 1 << 32
CHUNK = 65536
LENGTH = TOP + 2 * CHUNK


def rpc(server, op, body):
    frame = server._execute(sfs.Frame(op, 1, 1, body, 0))
    return sfs.try_frame(frame, 0)[2].payload


def exercise(proc, fs):
    server = sfs.Server(fs)
    name = b"/.os32-manifest/new"
    assert rpc(server, sfs.T_STAT64, bytes([len(name)]) + name) == struct.pack("<iBQI", 0, 1, 32, 0)
    assert rpc(server, sfs.T_STAT, b"\x02/x") == struct.pack("<i", sfs.ERR_IO)
    assert rpc(server, sfs.T_LIST, bytes(4) + b"\x01/")[9:13] == b"\xff" * 4
    pair = Pair(proc)
    host = pair.host
    host.io = BulkIO(fs)
    tx, rx = proc.stdin, proc.stdout
    try:
        while True:
            msg = rx.read(8)
            if not msg:
                raise Failure("guest exited early")
            op, rid = struct.unpack("<II", msg)
            if op == 0xffffffff:
                return
            if op == 100:
                length, = struct.unpack("<I", rx.read(4))
                response = rpc(server, rid, rx.read(length))
                tx.write(struct.pack("<I", len(response)) + response)
            elif op == 101:
                if rid:
                    host.sent = host.grant = rid
                    pair.queue.clear()
                else:
                    host.last -= 6
            elif not op:
                pair.now = rid
                host.poll()
                if pair.queue:
                    code, flags, ident, seq, ack, body = pair.queue.pop(0)
                    tx.write(struct.pack("<7I", code, ident, len(body), bool(pair.queue),
                                         flags, seq, ack) + body)
                else:
                    tx.write(bytes(16))
            else:
                length, flags, seq, ack = struct.unpack("<4I", rx.read(16))
                host.receive(op, flags, rid, seq, ack, rx.read(length))
            tx.flush()
    finally:
        host.retire()


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "guest"
        build_guest(exe, "sfs_wide_host.c")
        root = Path(tmp) / "root"
        root.mkdir()
        path = root / "x"
        with path.open("wb") as f:
            f.truncate(LENGTH)
            for i, pos in enumerate((TOP//2-CHUNK, TOP//2, TOP-CHUNK, TOP, TOP+CHUNK), 1):
                f.seek(pos)
                f.write(bytes([i]))
        fs = sfs.HostFS(root, allow_write=["/"])
        try:
            with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                exercise(proc, fs)
            with path.open("rb") as f:
                assert f.read(2) == bytes(2)
                f.seek(LENGTH)
                assert f.read() == b"AB"
        finally:
            fs.close()


if __name__ == "__main__":
    main(lambda config: None, verify)
