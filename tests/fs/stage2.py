"""PC-98 rescue FD stage 2 update and recovery through install's argv entry."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.fs.install_replace import COMMON, FIX, compile_exe, program, user_flags
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        exe = folder / "installer"
        compile_exe([*user_flags("pc98"), program(folder, "install", "pc98"),
                     FIX.parent / "stage2.c", *COMMON, "sys/platform/pc98/install_target.c",
                     "sys/platform/pc98/install_plan.c", "sys/platform/pc98/install_disk.c",
                     "sys/fs/pc98pt.c", "-o", exe])
        exercise(folder, exe)


def exercise(folder, exe):
    disk = folder / "disk"
    (folder / "sys").mkdir()
    (folder / "host").mkdir()
    loader = folder / "sys/loader_h.bin"
    backup = folder / "host/stage2.bin"
    record = folder / "host/stage2.id"
    first, end = 2*512, 18*512
    image = bytearray(bytes(range(256)) * 8192)
    image[8:10] = bytes([8, 17])
    image[510:first] = b"\x55\xaa" + bytes(512)
    image[512:514] = b"\x80\xe2"
    struct.pack_into("<H", image, 512+10, 12)
    struct.pack_into("<H", image, 512+14, 29)
    image[528:532] = b"OS32"
    old = image[first:end]
    identity = struct.pack("<III20s", 0, 4096, zlib.crc32(old), b"ATA-1")
    new = b"loader!" * 813
    updated = image[:first] + new.ljust(8192, b"\0") + image[end:]

    def run(action, fault, expected, rc=1, drive="hd0"):
        result = subprocess.run(["qemu-i386", exe, fault, "/sbin/install.bin", "--stage2",
                                 drive, action], cwd=folder, capture_output=True, timeout=10)
        if result.returncode != rc or disk.read_bytes() != expected:
            raise Failure(f"stage2 {action} {fault} {drive}: rc={result.returncode} {result.stdout!r}")
        return result.stdout

    def reset(source=new):
        backup.unlink(missing_ok=True)
        record.unlink(missing_ok=True)
        disk.write_bytes(image)
        loader.write_bytes(source)

    reset()
    out = run("update", "lan", updated, 0)
    if (backup.read_bytes() != old or record.read_bytes() != identity or
            f"{zlib.crc32(updated[first:end]):08x}".encode() not in out):
        raise Failure("stage2 backup, identity or displayed CRC")
    run("update", "existing", updated)
    if backup.read_bytes() != old or record.read_bytes() != identity:
        raise Failure("stage2 backup overwritten")
    loader.unlink()
    for fault in ("serial", "capacity", "denied", "cancel"):
        run("restore", fault, updated)
    for offset in (0, 4, 8, 12):
        bad = bytearray(identity)
        bad[offset] ^= 1
        record.write_bytes(bad)
        run("restore", f"id-{offset}", updated)
    record.write_bytes(identity)
    for bad in (old[:-1], old+b"!", old[::-1]):
        backup.write_bytes(bad)
        run("restore", "bad-backup", updated)
    backup.write_bytes(old)
    run("restore", "ok", image, 0)

    for fault in ("denied", "local", "hdd", "blank", "sasi", "read", "readonly",
                  "short", "corrupt", "cancel"):
        reset()
        run("update", fault, image)
    reset()
    run("update", "wrong-drive", image, drive="hd1")
    run("invalid", "usage", image)
    overlap = image.copy()
    overlap[522] = 0
    disk.write_bytes(overlap)
    run("update", "overlap", overlap)
    for size in (0, 8193, 8192):
        source = b"A"*size
        reset(source)
        if size == 8192:
            run("update", "full", image[:first]+source+image[end:], 0)
        else:
            run("update", f"size-{size}", image)
    for fault in ("sector", "partial", "final"):
        reset()
        stop = end if fault == "final" else first+4*512
        run("update", fault, updated[:stop]+image[stop:])
        run("restore", "recover", image, 0)


if __name__ == "__main__":
    main(lambda config: None, verify)
