"""PC-98 HDD and rescue FD stage 2 update and recovery through install's argv entry."""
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
        compile_exe([*user_flags(folder, "pc98"), program(folder, "install", "pc98"),
                     FIX.parent / "stage2.c", *COMMON, "sys/platform/pc98/install_target.c",
                     "sys/platform/pc98/install_hdprep.c", "sys/platform/pc98/install_plan.c", "sys/platform/pc98/install_disk.c",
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
    image[4:11] = b"IPL1" + bytes([8, 17, 0x80])
    image[510:first] = b"\x55\xaa" + bytes(512)
    image[512:514] = b"\x80\xe2"
    struct.pack_into("<H", image, 512+10, 12)
    struct.pack_into("<H", image, 512+14, 29)
    image[528:532] = b"OS32"
    old = image[first:end]
    identity = struct.pack("<III20s", 0, 4096, zlib.crc32(old), b"ATA-1")
    new = b"loader!" * 813
    updated = image[:first] + new.ljust(8192, b"\0") + image[end:]

    def run(action, fault, expected, rc=1, drive="hd0", option="--stage2", args=()):
        result = subprocess.run(["qemu-i386", exe, fault, "/sbin/install.bin", option,
                                 drive, action, *args], cwd=folder, capture_output=True, timeout=10)
        if result.returncode != rc or disk.read_bytes() != expected:
            raise Failure(f"stage2 {action} {fault} {drive}: rc={result.returncode} {result.stdout!r}")
        if fault.startswith("hdd-"):
            fault = fault[4:]
            if b"[y/N]" in result.stdout or b"HDD Installer" in result.stdout:
                raise Failure("stage2 unexpected interaction")
            if fault == "preview":
                return result.stdout
            if rc and (b"INCOMPLETE" not in result.stdout or b"restore" not in result.stdout):
                raise Failure(f"stage2 {action} {fault} missing recovery instructions")
        skipped = "このドライブは FLUSH CACHE に対応しない。読み戻しで照合済み".encode()
        if (skipped in result.stdout) != (fault == "unsupported" and not rc):
            raise Failure("stage2 incorrect readback notice")
        if fault.startswith("unsupported") and b"flush ok" in result.stdout:
            raise Failure("stage2 claimed unsupported flush")
        notice = skipped if fault == "unsupported" else b"flush ok"
        if not rc and not 0 <= result.stdout.find(notice) < result.stdout.find(b"Stage 2 verified"):
            raise Failure("stage2 missing flush or verification")
        if rc and b"Stage 2 verified" in result.stdout:
            raise Failure("stage2 reported success on failure")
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
    out = run("restore", "typo", image, option="--stage-2")
    if b"Usage: install" not in out or b"HDD Installer" in out:
        raise Failure("stage2 typo entered normal installation")

    def refuse(source, fault, reason):
        disk.write_bytes(source)
        out = run("update", fault, source)
        if reason not in out or b"[y/N]" in out or backup.exists() or record.exists():
            raise Failure(f"stage2 refusal {fault}: {out!r}")

    for fault in ("unmeasured", "unqueried", "invalid"):
        refuse(image, fault, b"BIOS geometry unavailable")
    for offset in (4, 10, 510):
        bad = image.copy()
        bad[offset] ^= 1
        refuse(bad, f"ipl-{offset}", b"Invalid hd0 IPL")
    # C/H/S 0/1/0 starts at LBA 17 under BIOS 8/17, but 32 under IPL 8/32.
    overlap = image.copy()
    overlap[521] = 1
    overlap[522] = 0
    overlap[526] = 10
    mismatch = overlap.copy()
    mismatch[9] = 32
    refuse(mismatch, "mismatch", b"geometry mismatch")
    bad = image.copy()
    bad[8] = 7
    refuse(bad, "heads", b"geometry mismatch")
    disk.write_bytes(overlap)
    run("update", "overlap", overlap)
    for size in (0, 8193, 8192):
        source = b"A"*size
        reset(source)
        if size == 8192:
            run("update", "full", image[:first]+source+image[end:], 0)
        else:
            run("update", f"size-{size}", image)
    reset()
    run("update", "unsupported", updated, 0)
    run("restore", "unsupported", image, 0)
    for fault in ("sector", "partial", "flush", "identify", "final", "unsupported-final"):
        reset()
        stop = first+4*512 if fault in ("sector", "partial") else end
        out = run("update", fault, updated[:stop]+image[stop:])
        if fault in ("flush", "identify", "unsupported-final"):
            reason = {"flush": b"flush failed", "identify": b"IDENTIFY failed",
                      "unsupported-final": b"INCOMPLETE"}[fault]
            if (reason not in out or b"INCOMPLETE" not in out or b"flush ok" in out or
                    backup.read_bytes() != old or record.read_bytes() != identity):
                raise Failure(f"stage2 {fault} failure or backup")
            run("restore", fault, image)
        run("restore", "recover", image, 0)

    def crc(contents):
        return f"{zlib.crc32(contents[first:end]):08x}"

    remote = folder / "host/new.bin"

    def write(fault, expected=image, rc=1, confirm=crc(image), next_crc=crc(updated),
              serial="ATA-1", sectors="4096"):
        args = ["/host/new.bin"]
        if confirm is not None:
            args.extend(["--confirm", confirm, next_crc, serial, sectors])
        return run("write", "hdd-"+fault, expected, rc, args=args)

    def restore(fault, expected, rc=1, confirm=crc(updated), serial="ATA-1", sectors="4096"):
        return run("restore", "hdd-"+fault, expected, rc, args=["--confirm", confirm, serial, sectors])

    def no_backup():
        if backup.exists() or record.exists():
            raise Failure("stage2 premature backup")

    reset()
    remote.write_bytes(new)
    out = write("preview", rc=0, confirm=None)
    for field in ("hd0", "serial=ATA-1", "sectors=4096", f"Current CRC32={crc(image)}",
                  f"New CRC32={crc(updated)}", "Preview only"):
        if field.encode() not in out or b"verified" in out:
            raise Failure(f"stage2 preview {field}: {out!r}")
    no_backup()
    run("write", "old-cli", image, args=["/host/new.bin", "--confirm", crc(image)])
    for confirm in (crc(updated), "", crc(image)[:7], crc(image)+"0", "0x"+crc(image)):
        write("mismatch", confirm=confirm)
    write("new-crc", next_crc=crc(image))
    write("wrong-serial", serial="ATA-2")
    write("wrong-sectors", sectors="4097")
    for sectors in ("4096x", "4294971392", "-4096", " 4096"):
        write("invalid-sectors", sectors=sectors)
    for fault in ("denied", "absent", "local", "fd", "hd1", "unmounted", "stale",
                  "unmeasured", "no-ata", "table-read", "blank", "sasi", "read", "readonly"):
        write(fault)
    # The mounted OS32 partition itself begins at LBA 17.
    disk.write_bytes(overlap)
    write("overlap", overlap)
    disk.write_bytes(image)
    for size in (8193, 0):
        remote.write_bytes(b"X"*size)
        if b"Invalid stage 2 image" not in write(f"size-{size}"):
            raise Failure(f"stage2 write hdd-size-{size} missed image size")
    remote.write_bytes(new+b"!")
    write("grew")  # stat still returns the approved prefix length
    remote.write_bytes(new)
    write("short-image")
    no_backup()

    # Last slot, C/H/S 0/1/0 = LBA 17 under BIOS 8/17, LBA 34 under ATA 4/34.
    # Both geometries put the mounted OS32 entry at LBA 1632.
    def other(source, sector=0, head=1, last=0):
        table = source.copy()
        entry = 512 + 15*32
        table[entry+1] = 0x21
        struct.pack_into("<BBH", table, entry+8, sector, head, 0)
        struct.pack_into("<H", table, entry+14, last)
        return table

    for fault, source in (("other", other(image)), ("bad-head", other(image, head=8))):
        disk.write_bytes(source)
        write(fault, source)
        no_backup()
    reset()
    disk.write_bytes(other(image, sector=1, last=30))
    write("past-end", other(updated, sector=1, last=30), 0)
    restore("past-end", other(image, sector=1, last=30), 0)
    for fault, sector in (("safe", 1), ("invalid", 0), ("unqueried", 0)):
        reset()
        disk.write_bytes(other(image, sector))
        write(fault, other(updated, sector), 0)
        restore(fault, other(image, sector), 0)
    for size in (1, 8192):
        reset()
        source = b"X"*size
        remote.write_bytes(source)
        write(f"changed-{size}")
        no_backup()
        expected = image[:first]+source.ljust(8192, b"\0")+image[end:]
        write(f"size-{size}", expected, 0, next_crc=crc(expected))
    remote.write_bytes(new)
    for fault in ("short", "corrupt", "bad-id"):
        reset()
        write(fault)
        if fault == "short" and record.exists():
            raise Failure("stage2 write hdd-short continued after short backup")
    reset()
    out = write("lan", updated, 0, crc(image).upper())
    if (backup.read_bytes() != old or record.read_bytes() != identity or
            f"old CRC32={crc(image)} new CRC32={crc(updated)}".encode() not in out):
        raise Failure("stage2 HDD backup or CRC")
    write("existing", updated, confirm=crc(updated))
    run("restore", "old-cli", updated, args=["--confirm", crc(updated)])
    restore("mismatch", updated, confirm=crc(image))
    restore("wrong-serial", updated, serial="ATA-2")
    restore("wrong-sectors", updated, sectors="4097")
    disk.write_bytes(other(updated))
    restore("other", other(updated))
    disk.write_bytes(updated)
    if backup.read_bytes() != old or record.read_bytes() != identity:
        raise Failure("stage2 rejected restore changed backup")
    for fault in ("serial", "capacity", "overlap", "absent", "denied", "corrupt", "bad-id"):
        restore(fault, updated)
    run("restore", "hdd", updated)
    out = restore("lan", image, 0)
    if f"old CRC32={crc(updated)} new CRC32={crc(image)}".encode() not in out:
        raise Failure("stage2 HDD restore CRC")
    reset()
    write("unsupported", updated, 0)
    restore("unsupported", image, 0)
    for fault in ("sector", "partial", "flush", "identify", "final", "unsupported-final"):
        reset()
        stop = first+4*512 if fault in ("sector", "partial") else end
        damaged = updated[:stop]+image[stop:]
        write(fault, damaged)
        restore("recover", image, 0, crc(damaged))

if __name__ == "__main__":
    main(lambda config: None, verify)
