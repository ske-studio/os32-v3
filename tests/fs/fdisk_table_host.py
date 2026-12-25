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
                if env.get("MOUNTED") and status == 0:
                    raise Failure("FAIL mounted deletion")
                raise Failure(f"{keys!r} rc={result.returncode} {result.stdout}")
            run.output = result.stdout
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
        if run.output.count("PC-98 table") != 2:
            raise Failure("table after adding the second partition")
        second = two[544:576]
        if (two[:544] != base[:544] or two[576:] != base[576:] or
                second[:2] != b"\x62\xe2" or
                pc98pt.entry_range(second, 16, 63) != (132 * 1008, 130 * 1008)):
            raise Failure("alignment or preserved bytes")
        old_mid = two[:544] + b"\0" + two[545:]
        again = run(old_mid, "d\n2\nn\n\n\n64\n" + add + "yes\n", 0)
        if again[:576] != old_mid[:576] or again[576:578] != b"\x62\xe2":
            raise Failure("existing mid zero")
        delete = "d\n2\nw\nyes\n"
        check_busy(run, two, 2, "/mnt")
        check_busy(run, two, 1, "/", ROOT="1")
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
        # 187 MiB rounds down to 379 cylinders. Starting at 133 reaches 512.
        if run(base, "n\nfat\n134064\n187\nw\nyes\n", 0) != base:
            raise Failure("manual FAT size consumes reserved cylinder")
        fill = "n\nfat\n\n\nw\nyes\n"
        whole = run(base, fill, 0, FULL_BIOS="1")
        if sum(pc98pt.entry_range(whole[544:576], 16, 63)) != 1024 * 1008:
            raise Failure("unnecessary reservation")
        front = run(base, fill, 0)
        start = 511 * 1008
        if sum(pc98pt.entry_range(front[544:576], 16, 63)) != start:
            raise Failure("FAT split")
        append = "n\n\n\n\nw\nyes\n"
        # Keep this case below 65536 cylinders so an uncapped end is encodable.
        beyond = run(front, append, 0)
        if beyond[:576] != front[:576] or beyond[590:592] != b"\xff\x01":
            raise Failure("FAIL visible end")
        large = run(front, append, 0, LARGE="1")
        size = 268435440 - start
        tail = large[576:608]
        if (tail != pc98pt.make_ext(start, size, 16, 63, 512) or
                tail[16:] != b"OS32 END 041040 " or
                pc98pt.entry_range(tail, 16, 63) != (start, size)):
            raise Failure("LBA28 end")
        smaller = pc98pt.make_os32(2016, 65 * 1008, 16, 63)
        for image in (large, front[:576] + pc98pt.make_ext(start, 1008, 16, 63, 512) + front[608:]):
            rebuilt = run(image, "d\n1\nn\n\n\n32\nw\nyes\n", 0, LARGE="1")
            if rebuilt != image[:512] + smaller + image[544:]:
                raise Failure("recreate boot before FAT and second OS32")
        kept = pc98pt.make_os32(67 * 1008, 65 * 1008, 16, 63)
        image = empty[:512] + b"\xa1\xa1" + smaller[2:] + kept + empty[576:]
        added = run(image, "d\n1\nn\n\n\n32\nw\nyes\n", 0)
        if any(added[512:544]) or added[544:576] != kept or added[576:578] != b"\x62\xe2":
            raise Failure("existing boot partition lost its place")
        previous = 0
        for off in (512, 544, 576):
            mid, sid, reserved, ss, sh, sc, es, eh, ec = struct.unpack_from(
                "<BBH4xBBHBBH", large, off)
            if not (mid and sid and not reserved and previous < sc <= ec < 512 and
                    sh < 16 and eh < 16 and ss < 63 and es < 63 and
                    (sc, sh, ss) < (ec, eh, es)):
                raise Failure("foreign CHS")
            previous = ec

        def listing(image, **env):
            run(image, "", 0, "-l", **env)
            return [line.split() for line in run.output.splitlines()
                    if line.lstrip().startswith(("!", "-", "3 "))]

        installed = empty[:512] + pc98pt.make_os32(2016, 510 * 1008, 16, 63) + empty[544:]
        if listing(installed) or "inside the BIOS range" not in run.output:
            raise Failure("FAIL hidden gap")
        if listing(large) != [["!", "3", str(start), str(size), str(size // 2048), "OS32"]]:
            raise Failure("clipped partition")
        if run(large, "d\n3\nw\nyes\n", 0) != large:
            raise Failure("clipped deletion")
        if listing(large, LARGE="1")[0][:3] != ["3", str(start), str(size)]:
            raise Failure("restored capacity")
        erased = large[:592] + bytes(16) + large[608:]
        if any(row[0] == "-" for row in listing(erased, LARGE="1")):
            raise Failure("FAIL hidden gap")
        for name in (b"OS32 END 000001 ", b"OS32 END 04104X ", b"OS32 END 0410400"):
            if listing(large[:592] + name + large[608:])[0][2] != "1008":
                raise Failure("ordinary name")
        too_far = large[:592] + b"OS32 END 041041 " + large[608:]
        if listing(too_far, LARGE="1")[0][:4] != ["!", "3", "0", "0"]:
            raise Failure("LBA28 overflow")
        named_fat = front[:560] + tail[16:] + front[576:]
        if run(named_fat, append, 0, LARGE="1")[576:608] != tail:
            raise Failure("FAT name interpreted as extension")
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


def check_busy(run, image, number, mount, **env):
    if (run(image, f"d\n{number}\nq\n", 0, MOUNTED="1", **env) != image or
            f"partition {number} is in use (mounted on {mount})" not in run.output):
        raise Failure("FAIL mounted deletion")


def verify_apm(run, base, add):
    run(base, "", 0, "-l", "0")
    run(base, add + "no\n", 2, CANCEL_WRITE="1")
    run(base, "d\n2\nw\nyes\n", 1, MOUNTED="1")
    check_busy(run, base, 3, "/")
    run(bytes(len(base)), "w\n", 1)
    foreign = bytearray(len(base))
    foreign[510:512] = b"\x55\xaa"
    run(foreign, "w\n", 1)
    if "IBM PC" not in run.output:
        raise Failure("IBM PC table named as Apple")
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
