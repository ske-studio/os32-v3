"""Run the interactive command on a file and decode the table independently."""
import os
from pathlib import Path
import subprocess
import sys
import struct
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tools import pc98pt, apm_dump


def verify(config):
    with tempfile.TemporaryDirectory() as directory:
        tmp = Path(directory)
        exe = tmp / "fdisk"
        subprocess.run([sys.executable, "tools/gen_messages.py", "--out", tmp], check=True)
        cc = ["cc", "-Wno-attributes", "-ffunction-sections", "-I.",
              "-Isdk/include/os32", "-Isdk/include", "-Isys/include",
              "-Iuserland/lib", "-I" + str(tmp / "gen/i18n")]
        if config == "powermac":
            bridge = "userland/cmds/fdisk/"
            cc.insert(1, "-iquote" + bridge + "compat")
            cc += ["-Isys/platform/powermac", "-Ilib/pdisk", "-I" + bridge,
                   "-I" + bridge + "compat"]
            obj = tmp / "pdisk.o"
            subprocess.run(cc + ["-include", bridge + "pdisk_compat.h", "-c",
                                 "lib/pdisk/partition_map.c", "-o", obj], check=True)
            cc += ["-DTEST_APM", obj, bridge + "pdisk_media.c", bridge + "pdisk_shim.c",
                   "sys/platform/powermac/fdisk_backend.c", "sys/platform/powermac/install_target.c"]
        else:
            cc += ["-Isys/platform/pc98", "sys/fs/pc98pt.c", "sys/fs/pc98pt_edit.c",
                   "sys/platform/pc98/install_plan.c", "sys/platform/pc98/install_hdprep.c",
                   "sys/platform/pc98/fdisk_backend.c"]
        subprocess.run(cc + ["tests/support/fixtures/fdisk_table.c", "userland/cmds/fdisk/fdisk.c",
                             "-Wl,--gc-sections,--wrap=main", "-o", exe], check=True)
        disk = tmp / "disk"
        empty = bytes(1024) + b"payload"
        root = pc98pt.make_os32(2016, 130 * 1008, 16, 63)
        base = empty[:512] + root + empty[544:]

        def run(before, keys, status, *args, **env):
            disk.write_bytes(before)
            result = subprocess.run([exe, *args], cwd=tmp, input=keys, text=True,
                                    stdout=subprocess.PIPE, env={**os.environ, **env}, timeout=10)
            after = disk.read_bytes()
            if result.returncode != status or (status or args) and before != after:
                raise Failure(f"{keys!r} rc={result.returncode} {result.stdout}")
            return after

        add = "n\n\n\n64\nw\n"
        if config == "powermac":
            image = subprocess.check_output([exe], env={**os.environ, "INSTALL_MAP": "1"})
            verify_apm(run, image + bytes(60 * 512) + b"payload", add)
            return
        if run(empty, add + "yes\n", 0) != base:
            raise Failure("first partition")
        run(base, "", 0, "-l", "0")
        run(base, add + "yes!\n", 2, CANCEL_WRITE="1")
        run(base, "d\n1\nq\ny\n", 2)
        two = run(base, add + "yes\n", 0)
        second = two[544:576]
        if (two[:544] != base[:544] or two[576:] != base[576:] or
                second[:2] != b"\x00\xe2" or
                pc98pt.entry_range(second, 16, 63) != (132 * 1008, 130 * 1008)):
            raise Failure("alignment or preserved bytes")
        delete = "d\n2\nw\nyes\n"
        run(two, delete, 1, MOUNTED="1")
        run(two, "d\n1\nw\nyes\n", 1, MOUNTED="1", ROOT="1")
        if run(base, "d\n1\nw\nyes\n", 0) != empty:
            raise Failure("explicit offline boot deletion")
        overlap = base[:544] + root + base[576:]
        if run(overlap, delete, 0) != overlap:
            raise Failure("overlap deletion")
        outside = pc98pt.make_os32(1024 * 1008, 1008, 16, 63)
        clipped = base[:544] + outside + base[576:]
        if run(clipped, delete, 0) != clipped:
            raise Failure("out-of-range deletion")
        run(empty[:256] + root + empty[288:], add + "yes\n", 1, SASI="1")
        if run(two, delete, 0) != base:
            raise Failure("delete")
        fat = run(base, "n\nfat\n\n64\nw\nyes\n", 0)
        if fat[544:546] != b"\xa1\xa1":
            raise Failure("FAT16")
        # Other systems only see what the BIOS shows, so a FAT partition must end inside it.
        if run(base, "n\nfat\n516097\n64\nw\nyes\n", 0) != base:
            raise Failure("FAT beyond BIOS")
        beyond = run(fat, "n\n\n516097\n\nw\nyes\n", 0)
        if beyond[:576] != fat[:576] or pc98pt.entry_range(beyond[576:608], 16, 63) != (516096, 516096):
            raise Failure("BIOS split or DOS preservation")
        mbr = bytearray(empty)
        mbr[450] = 0xee
        mbr[454] = mbr[458] = 1
        mbr[510:512] = b"\x55\xaa"
        run(mbr, "", 0, "-l")
        run(mbr, add + "yes\n", 1)
        mbr[458:462] = b"\xff" * 4
        run(mbr, add + "yes\n", 1)
        for bad in ("0", "4294967295", "99999999999"):
            if run(base, f"n\n\n\n{bad}\nw\n", 0) != base:
                raise Failure("size " + bad)
        run(base, add, 2, CANCEL_WRITE="1")
        run(base, "\x1b[A\n" + add, 2, CANCEL_WRITE="1")
        full = bytearray(empty)
        for i in range(16):
            full[512 + 32 * i:544 + 32 * i] = pc98pt.make_os32(2016 + i * 1008, 1008, 16, 63)
        if run(full, add, 0) != full:
            raise Failure("full table")


def verify_apm(run, base, add):
    run(base, "", 0, "-l", "0")
    run(base, add + "no\n", 2, CANCEL_WRITE="1")
    run(base, "d\n2\nw\nyes\n", 1, MOUNTED="1")
    run(base, "d\n3\nw\nyes\n", 1, MOUNTED="1")
    run(bytes(len(base)), "w\n", 1)
    run(base, "n\n\n\n64\nq\ny\n", 2)
    offline = run(base, "d\n2\nw\nyes\n", 0)
    if list(apm_dump.entries(offline))[1][2] != "Apple_Free":
        raise Failure("explicit offline deletion")
    # Splitting free entry 2 must not silently move the boot root at 3.
    run(offline, "n\n\n\n4\nw\nyes\n", 1)
    changed = run(base, add + "yes\n", 0)
    rows = list(apm_dump.entries(changed))
    if rows[3:] != [(540736, 131072, "Apple_UNIX_SVR2", b"OS32"),
                    (671808, 360384, "Apple_Free", b"")]:
        raise Failure("installer gap")
    removed = run(changed, "d\n4\nw\nyes\n", 0)
    if list(apm_dump.entries(removed))[3:] != [(540736, 491456, "Apple_Free", b"")]:
        raise Failure("free merge")
    fat = run(base, "n\nfat\n\n64\nw\nyes\n", 0)
    if list(apm_dump.entries(fat))[3][2] != "DOS_FAT_16":
        raise Failure("APM FAT")
    driver = bytearray(base)
    struct.pack_into(">HIHH", driver, 16, 1, 540736, 16, 1)
    for i in range(1, 4):
        struct.pack_into(">I", driver, 512*i + 4, 4)
    struct.pack_into(">H2xIII32s32s", driver, 2048, 0x504d, 4, 540736, 16,
                     b"Mac", b"Apple_Driver43")
    driver[2148:2152] = bytes.fromhex("12345678")
    driver[2559] = 0xab
    if run(driver, "d\n4\nw\nyes\n", 0) != driver:
        raise Failure("driver deletion")
    described = bytearray(driver)
    described[2096:2128] = b"Vendor".ljust(32, b"\0")
    if run(described, "d\n4\nw\nyes\n", 0) != described:
        raise Failure("descriptor-only driver deletion")
    after = run(driver, add + "yes\n", 0)
    for i in range(1, 5):
        struct.pack_into(">I", driver, 512*i + 4, 6)
    if after[:2560] != driver[:2560] or after[3584:] != driver[3584:]:
        raise Failure("FAIL preserved APM bytes")
    if list(apm_dump.entries(after))[4][0] != 540752:
        raise Failure("driver extent")


if __name__ == "__main__":
    main(lambda config: None, verify)
