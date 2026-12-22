"""LAN_BULK_DESIGN 補い 5. SerialFS and BulkLedger share a millisecond clock."""
from concurrent.futures import Future
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.lan_bulk_link import FIX, ROOT, HOSTDOWN, Pair, b, include_flags
from tests.support.media import Failure, main


class Files(Pair):
    silent = False
    fail_at = None
    late = None

    def submit(self, op, *args):
        result = self.error.get(op, 0)
        if op == "open":
            path, write, flags, off, size = args
            assert path == b"x" and size <= 32768
            if write:
                assert flags & 1
                if flags & 2:
                    self.trunc += 1
                    self.saved.clear()
            result = (23, size if write else min(size, max(0, len(self.saved) - off)))
        elif op == "pread":
            _, off, size = args
            result = bytes(self.saved[off:off+size])
        elif op == "pwrite":
            _, off, data = args
            if off == self.fail_at:
                result = -1
            else:
                self.saved[off:off+len(data)] = data
                result = len(data)
        future = Future()
        future.set_result(result)
        return future

    def call(self, cmd, size, offset=0, data=b""):
        self.trunc = 0
        self.opens = []
        self.steps = 0
        tx, rx = self.proc.stdin, self.proc.stdout
        tx.write(struct.pack("<III", ord(cmd), size, offset) + data)
        tx.flush()
        for _ in range(5000):
            op, rid = struct.unpack("<Ii", rx.read(8))
            if op == 0xffffffff:
                waits, bad, self.turns = struct.unpack("<III", rx.read(12))
                assert not bad and (self.turns < 3 or waits), (cmd, waits, bad)
                if cmd not in "wa" and rid > 0:
                    assert rx.read(rid) == self.saved[offset:offset+rid]
                return rid
            if not op:
                self.steps += 1
                self.now = rid
                self.host.poll()
                code, ident, body = self.queue.pop(0) if self.queue else (0, 0, b"")
                if cmd == "f" and size == 1025 and code == b.DATA and b.DATA_BODY.unpack(body)[1] == 1024:
                    self.late = (code, ident, body)
                    code, ident, body = 0, 0, b""
                tx.write(struct.pack("<4I", code, ident, len(body), bool(self.queue)) + body)
                tx.flush()
                continue
            length, = struct.unpack("<I", rx.read(4))
            body = rx.read(length)
            if op == 10:  # RELEASE
                self.host.release(rid)
                self.send(6, rid, b"")
            elif op >= b.OPEN:
                if op == b.OPEN:
                    assert self.steps >= 2
                    self.opens.append(rid)
                if not self.silent:
                    self.deliver((op, rid, body))
        raise Failure("bulk VFS mismatch: no completion")

    def exercise(self):
        pattern = bytes(i % 251 for i in range(100000))
        for n in (0, 1, 1024, 1025, 32767, 32768, 32769, 100000):
            self.saved[:] = b"old"
            assert self.call("w", n, data=pattern[:n]) == n and self.trunc == 1, n
            assert self.saved == pattern[:n]
            assert self.call("f" if n == 32769 else "r", n) == n, n
            assert self.call("s", 100, n) == 0
        assert self.call("s", 100000, 7) == 99993
        assert self.call("a", 0) == 0 and not self.opens
        assert self.call("a", 32769, 7, pattern[:32769]) == 32769 and not self.trunc
        assert self.saved[7:32776] == pattern[:32769]
        # Keep frame 1 past expiry, after frame 0 has already been saved.
        assert self.call("f", 1025) == HOSTDOWN and self.late
        self.queue.insert(0, self.late)
        assert self.call("p", 0) == 0
        self.fail_at = 32768
        assert self.call("w", 32769, data=pattern[:32769]) < 0 and len(self.saved) == 32768
        self.error["close"] = -1
        assert self.call("w", 1, data=b"x") == -1
        self.error.clear()
        assert self.call("i", 1) == -1 and not self.turns
        self.silent = True
        assert self.call("r", 1) == HOSTDOWN and 990 <= self.turns <= 1010
        previous = self.opens[0]
        self.silent = False
        assert self.call("r", 1) == 1 and self.opens[0] > previous
        assert self.call("d", 1) == HOSTDOWN and 990 <= self.turns <= 1010


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "vfs"
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                        *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                        "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", "sys/fs/serialfs/sfs_proto.c",
                        "sys/fs/serialfs/serialfs.c",
                        "sys/fs/serialfs/sfs_bulk.c", FIX / "lan_bulk_vfs_host.c", "-o", exe], check=True)
        with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
            try:
                Files(proc).exercise()
            except AssertionError as exc:
                raise Failure(f"bulk VFS mismatch: {exc}") from exc


if __name__ == "__main__":
    main(lambda config: None, verify)
