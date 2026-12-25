"""LAN_STREAM_DESIGN §2. SerialFS and StreamLedger share a millisecond clock."""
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

    def open(self, path, *args):
        if path == b"install":
            self.opens.append(args[0])
            return self.image, len(self.image), 567
        if path == b"dir":
            return -8
        return super().open(path, *args)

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
                assert not bad, (cmd, waits, bad)
                if cmd not in "wa" and rid > 0:
                    source = self.image if cmd == "c" else self.saved
                    assert rx.read(rid) == source[offset:offset+rid]
                return rid
            if not op:
                self.steps += 1
                self.now = rid
                self.host.poll()
                frame = self.queue.pop(0) if self.queue else None
                if cmd == "f" and size == 1025 and frame and frame[0] == b.S_DATA and frame[3] >= 1024:
                    self.late = frame
                    frame = None
                if frame:
                    code, flags, ident, seq, ack, body = frame
                    tx.write(struct.pack("<7I", code, ident, len(body), bool(self.queue),
                                         flags, seq, ack) + body)
                else:
                    tx.write(struct.pack("<4I", 0, 0, 0, bool(self.queue)))
                tx.flush()
                continue
            length, flags, seq, ack = struct.unpack("<4I", rx.read(16))
            body = rx.read(length)
            if op >= b.S_OPEN and not self.silent:
                if op == b.S_OPEN:
                    assert self.steps >= 2
                self.host.receive(op, flags, rid, seq, ack, body)
        raise Failure("bulk VFS mismatch: no completion")

    def exercise(self):
        original = self.saved
        self.saved = original[:40]
        assert self.call("o", 40) == 0
        self.saved.extend(b"yz")
        n = self.call("m", 42)
        assert n == 42, n
        self.saved = original
        assert self.call("u", 0) == 0 and not self.opens
        assert self.call("j", 0) == -8
        assert self.call("b", 0) == -17 and not self.opens
        assert self.call("o", 32768) == 0 and len(self.opens) == 1
        assert self.call("f", 32768) == 32768 and not self.opens
        assert self.call("o", 32768) == 0
        assert self.call("r", 1) == 1 and len(self.opens) == 1
        self.image = bytes(i % 239 for i in range(1 << 20))
        for offset in range(0, len(self.image), 65536):
            assert self.call("c", 65536, offset) == 65536
            assert self.opens == ([b.IMAGE_R] if not offset else [])
        assert self.call("r", 1) == 1
        assert self.call("c", 512) == 512 and self.opens == [b.IMAGE_R]
        pattern = bytes(i % 251 for i in range(100000))
        for n in (0, 1, 1024, 1025, 32767, 32768, 32769, 100000):
            self.saved[:] = b"old"
            assert self.call("w", n, data=pattern[:n]) == n and self.trunc == 1, n
            assert self.saved == pattern[:n]
            assert self.call("f" if n == 32769 else "r", n) == n, n
            assert len(self.opens) == int(n > 0)
            assert self.call("s", 100, n) == 0
        assert self.call("s", 100000, 7) == 99993
        assert self.call("s", 1, 100001) == 0
        assert self.call("r", 1) == 1
        assert self.call("s", 1, 1) == 1 and not self.opens
        assert self.call("r", 1) == 1 and len(self.opens) == 1
        assert self.call("a", 0) == 0 and not self.opens
        assert self.call("a", 32769, 7, pattern[:32769]) == 32769 and not self.trunc
        assert self.saved[7:32776] == pattern[:32769]
        # Keep frame 1 past expiry, after frame 0 has already been saved.
        assert self.call("f", 1025) == HOSTDOWN and self.late
        self.queue.insert(0, self.late)
        assert self.call("p", 0) == 0
        self.fail_at = 32768
        assert self.call("w", 32769, data=pattern[:32769]) < 0 and len(self.saved) == 32768
        self.fail_at = 0
        assert self.call("w", 1, data=b"x") == -1
        self.fail_at = None
        assert self.call("i", 1) == -1 and not self.turns
        self.silent = True
        assert self.call("r", 1) == HOSTDOWN and 925 <= self.turns <= 940
        # The read-only open is the same single wait (no retry while the link is down).
        assert self.call("o", 1) == HOSTDOWN and 925 <= self.turns <= 940
        previous = self.host.cur
        self.silent = False
        self.saved[:] = b"x"
        assert self.call("r", 1) == 1 and self.host.cur > previous
        assert self.call("d", 1) == HOSTDOWN and 990 <= self.turns <= 1010


def build_guest(exe, fixture):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    subprocess.run([cc, "-nostdlib", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                    "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                    "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), "-Isys/platform/powermac",
                    *include_flags(ROOT), "sys/net/link_notify.c", "sys/kern/kstring_c.c",
                    "sys/fs/serialfs/sfs_proto.c",
                    "sys/fs/serialfs/serialfs.c",
                    "sys/dev/block/netcd.c", "sys/fs/serialfs/sfs_bulk.c", FIX / fixture, "-o", exe], check=True)


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "vfs"
        build_guest(exe, "lan_bulk_vfs_host.c")
        with subprocess.Popen(["qemu-i386", exe], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
            try:
                Files(proc).exercise()
            except AssertionError as exc:
                raise Failure(f"bulk VFS mismatch: {exc}") from exc


if __name__ == "__main__":
    main(lambda config: None, verify)
