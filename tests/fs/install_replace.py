"""HDD installation design §3, §6 and final P1-1/P1-2. Exercise real installer
entry points with disposable media, and the real management/backend with IDE I/O doubles.
"""
from functools import lru_cache
from pathlib import Path
import os
import re
import json
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main
from tools.mkpkg import build_pkg
from tools.ops.kernel_includes import include_flags

FIX = ROOT / "tests/support/fixtures/install_replace"
BUILTIN_HEADERS = subprocess.check_output(["cc", "-print-file-name=include"], text=True).strip()
CC = ["cc", "-m32", "-nostdinc", "-isystem", BUILTIN_HEADERS, "-ffreestanding",
      "-Itests/support/fixtures/input_policy/include", "-nostdlib", "-static",
      "-fno-pie", "-no-pie", "-O1", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections"]
COMMON = ["-idirafter", Path(os.getenv("CROSS_DIR", Path.home() / "opt/cross")) / "i386-elf/include",
          "-DNDEBUG", "-Isys/kern", "lib/bootjson.c", "lib/corejson/core_json.c",
          "userland/lib/msg/os32_msg.c", FIX / "host.c", "sys/kern/kstring_c.c", "userland/system/inst_hdd.c", "userland/system/inst_disk.c",
          "userland/shell/hdprep_plan.c", "sys/fs/ext2/ext2_layout.c"]


def compile_exe(args):
    subprocess.run(CC + ([] if "-c" in args else [FIX / "start.S"]) + list(args), cwd=ROOT, check=True)


@lru_cache(maxsize=None)
def user_flags(folder, platform):
    return [message_include(folder), "-I.", "-Isdk/include/os32", "-Isys/platform/" + platform, "-Isys/include",
            "-Isys/fs", "-Iuserland/system", "-Iuserland/lib", "-DOS32_FEATURE_IDE=1"]


def program(folder, entry, platform, *flags):
    obj = folder / (platform + entry + ".o")
    compile_exe([*user_flags(folder, platform), *flags, "-c", "userland/system/" + entry + ".c", "-o", obj])
    subprocess.run(["objcopy", "--redefine-sym", "main=" + entry, obj], check=True)
    return obj


def pc98(folder):
    exe = folder / "pc98"
    compile_exe([*user_flags(folder, "pc98"), program(folder, "install", "pc98"),
                 program(folder, "cdinst", "pc98"), "userland/lib/rt/pkg.c", FIX / "pc98.c",
                 *COMMON, "sys/platform/pc98/install_target.c", "sys/platform/pc98/install_plan.c",
                 "sys/platform/pc98/install_disk.c", "sys/fs/pc98pt.c", "-o", exe])
    # Transcripts captured from 1e282a8213fa273b502fa4d97dd5bc2e172437e5 with
    # this fixture. Each kprintf call carries its original terminal attribute.
    transcripts = json.loads((FIX / "pc98.json").read_text())
    original = bytes(510) + b"\x55\xaa" + bytes((40960-1)*512)
    image = folder / "pc98.img"
    for case, expected in transcripts.items():
        result = subprocess.run(["qemu-i386", exe, case, image], capture_output=True, timeout=30)
        if result.returncode != expected["exit"] or result.stdout.decode() != expected["output"]:
            raise Failure(f"PC-98 install transcript or exit mismatch: {case}")
        if case != "success" and image.read_bytes() != original:
            raise Failure(f"PC-98 rejected installation changed image: {case}")

    # fdisk §7, O–Q. 64 sectors/cylinder. Keep non-default IPL and reserved bytes.
    for first, last in ((416, 639), (416, 720), (0, 639), (415, 639)):
        disk = bytearray(original)
        for slot, sid, lo, hi in ((0, 0xe2, 32, 415), (1, 0x21, first, 511), (2, 0xe2, 512, last)):
            off = 512 + slot*32
            struct.pack_into("<BBH2xH2xH2xH16s", disk, off, 0x80, sid, 0x1234, 7, lo, hi,
                             b"OS32" if sid == 0xe2 else b"DATA")
        tail = 416*64*512
        disk[tail:] = b"X" * (len(disk)-tail)
        image.write_bytes(disk)
        result = subprocess.run(["qemu-i386", exe, "reuse", image], capture_output=True, timeout=30)
        after = image.read_bytes()
        if first == 416:
            if (result.returncode or b"Type ERASE:" in result.stdout or b"Partitions kept: 2" not in result.stdout
                    or after[512:1024] != disk[512:1024] or after[18*512:32*64*512] != disk[18*512:32*64*512]
                    or after[32*64*512] != 0xfa or after[tail:] != disk[tail:]):
                raise Failure(f"PC-98 partition preservation mismatch: {last} {result.stdout!r}")
        elif result.returncode or b"Type ERASE:" not in result.stdout or after != disk:
            raise Failure(f"PC-98 unsafe reuse: {first}")

    pc98_packages(folder)
    # ROOT_SPLIT_DESIGN §5–6. Only the third partition is an eligible destination.
    cd = folder / "cd0/PC98"
    for name in ("GUI", "NORMAL"):
        (cd / (name + ".PKG")).write_bytes(build_pkg(name, 1, [
            ("/usr/" + name, cd / "fixture.bin")], False, 93))
    rear = folder / "hd0"
    (rear / "usr").mkdir(parents=True)
    home = rear / "home/user"
    for directory in ("home", "data"):
        (rear / directory).mkdir()
        (rear / directory / "keep").write_bytes(b"existing")
    disk = bytearray(original)
    for slot, sid, lo, hi in ((0, 0xe2, 32, 415), (1, 0x21, 416, 511), (2, 0xe2, 512, 639)):
        struct.pack_into("<BBH2xH2xH2xH16s", disk, 512 + slot*32, 0x80, sid, 0, 0, lo, hi, b"OS32")
    sb = (512*64 + 2)*512
    for dev, magic, free, log in (("hd0p1", 0xef53, 800, 0), ("hd1p3", 0xef53, 800, 0),
                                  ("hd0p2", 0xef53, 800, 0), ("hd0p3", 0, 800, 0),
                                  ("hd0p3", 0xef53, 1, 2), ("hd0p3", 0xef53, 800, 0),
                                  ("hd0p3", 0xef53, 800, 2)):
        for offset, value in ((4, 1024), (12, free), (16, 400), (24, log), (32, 8192),
                              (56, magic), (76, 1), (96, 2)):
            struct.pack_into("<I", disk, sb+offset, value)
        if log == 2 and free > 1 and dev == "hd0p3":
            (home / "keep").write_bytes(b"user")
        image.write_bytes(disk)
        result = subprocess.run(["qemu-i386", exe, "split", image, dev], cwd=folder,
                                capture_output=True, timeout=30)
        if dev != "hd0p3" or not magic or free == 1:
            if result.returncode != 1 or image.read_bytes() != disk or b"Additional files on" in result.stdout:
                raise Failure("cdinst accepted invalid split target")
        elif (result.returncode or json.loads((folder/"cfg").read_bytes()) != {"USRDEV":dev, "USRSKIP":0}
              or image.read_bytes()[416*64*512:] != disk[416*64*512:]):
            raise Failure(f"cdinst split install failed: {result.stdout}")
        elif not all((rear / path).is_dir() for path in ("home/user", "usr/bin", "usr/man")):
            raise Failure("cdinst missing rear directories including /home/user")
        elif (any((rear / path).read_bytes() != b"existing" for path in ("home/keep", "data/keep"))
              or (log == 2 and (home / "keep").read_bytes() != b"user")):
            raise Failure("cdinst changed existing rear files")

    for name in ("GUI", "NORMAL"):
        (cd / (name + ".PKG")).unlink()
    cd_records = json.loads((FIX / "pc98_cdinst.json").read_text())
    for case, expected in cd_records.items():
        result = subprocess.run(["qemu-i386", exe, case, image, "cdinst"], cwd=folder,
                                capture_output=True, text=True, timeout=30)
        if result.returncode != expected["exit"] or result.stdout != expected["output"]:
            raise Failure(f"PC-98 cdinst transcript or exit mismatch: {case}")
        if case != "success" and image.read_bytes() != original:
            raise Failure(f"PC-98 cdinst changed rejected image: {case}")

    for case in ("cancel", "erase", "io"):
        for command in ("install", "cdinst"):
            args = [command] if command == "cdinst" else []
            result = subprocess.run(["qemu-i386", exe, case, image, *args], cwd=folder,
                                    capture_output=True, text=True, timeout=30)
            expected = "cannot read LBA 0/1" if case == "io" else "Target: hd0 (IDE drive 0"
            if (result.returncode != int(case == "io") or expected not in result.stdout or
                image.read_bytes() != original or ("Type ERASE:" in result.stdout) != (case == "erase")):
                raise Failure(f"PC-98 {command} {case}: target, refusal or image mismatch")

    media_cases(folder, exe, "PC98", original)


def pc98_packages(folder):
    cd = folder / "cd0/PC98"
    cd.mkdir(parents=True)
    cell = cd / "fixture.bin"
    cell.write_bytes(bytes(512))
    (cd / "BOOT.PKG").write_bytes(build_pkg("BOOT", 1, [
        ("/boot/boot_hdd.bin", cell), ("/boot/loader_hdd.bin", cell)], False, 93))
    (cd / "MINIMAL.PKG").write_bytes(build_pkg("MINIMAL", 1, [
        ("/boot/vmkernel.lz4", cell), ("/sys/shell.bin", cell)], False, 93))


def pc98_wrapper(folder):
    exe = folder / "wrapper"
    compile_exe(["-fno-builtin", "-Itests/support/fixtures/input_policy", *include_flags(ROOT),
                 "-I.", FIX / "nosys.c", "sys/kapi/kapi_generated.c",
                 "sys/kern/kstring.c", "sys/kern/kstring_c.c", "-o", exe])
    rc = subprocess.run(["qemu-i386", exe], timeout=30).returncode
    if rc == 2:
        raise Failure("PC-98 flush authorization or result")
    if rc:
        raise Failure("PC-98 replacement slot changed state or did not return NOSYS")


def management(folder):
    override = folder / "platform_install_management.h"
    override.symlink_to(ROOT / "sys/platform/powermac/platform_install_management.h")
    flags = ["-fno-builtin", "-DOS32_FEATURE_IDE=1", "-I" + str(folder),
             "-Itests/support/fixtures/input_policy", *include_flags(ROOT),
             "-Isys/platform/powermac", "-I."]
    obj = folder / "management.o"
    compile_exe([*flags, "-finstrument-functions", "-c", FIX / "management.c", "-o", obj])
    exe = folder / "management"
    compile_exe([*flags, obj, FIX / "host.c", "sys/hal/block/dev.c", "sys/platform/powermac/partition_view.c",
                 "sys/platform/powermac/install_backend.c", "sys/fs/ext2/ext2_layout.c",
                 "sys/kern/kstring.c", "sys/kern/kstring_c.c", "-o", exe])
    result = subprocess.run(["qemu-i386", exe], timeout=30)
    if result.returncode:
        raise Failure(f"COMMIT recovery mismatch: {result.returncode}")


def packages(folder):
    cd = folder / "cd0"
    cd.mkdir()
    (folder / "hd0").mkdir()
    system = folder / "sys"
    system.mkdir()
    for name in ("shell.bin", "unicode.bin"):
        (system / name).write_bytes(name.encode())
    (cd / "KKC.DIC").write_bytes(b"words")
    (cd / "KKC.CON").write_bytes(b"costs")
    pkg_dir = cd / "PPC"
    pkg_dir.mkdir(exist_ok=True)
    volume = bytearray(8 * 1024 * 1024)
    volume[1024:1026] = volume[-1024:-1022] = b"BD"
    offsets = struct.pack(">II", 4096, 8192)
    crc = zlib.crc32(volume, zlib.crc32(offsets))
    (cd / "BOOT.HFS").write_bytes(volume)
    (cd / "PLAN.BIN").write_bytes(struct.pack(">III", 0x504d4231, len(volume), crc) + offsets)
    (pkg_dir / "BOOT.PKG").write_bytes(build_pkg("BOOT", 1, [
        ("/boot/boot.hfs", cd / "BOOT.HFS"), ("/boot/plan.bin", cd / "PLAN.BIN")], False, 94))
    (pkg_dir / "MINIMAL.PKG").write_bytes(build_pkg("MINIMAL", 1, [
        ("/sys/" + file.name, file) for file in sorted(system.iterdir())], False, 94))


def powermac(folder):
    exe = folder / "powermac"
    compile_exe([*user_flags(folder, "powermac"), program(folder, "install", "powermac"),
                 program(folder, "cdinst", "powermac"), FIX / "powermac.c", *COMMON,
                 "sys/platform/powermac/install_target.c", "userland/lib/rt/pkg.c", "-o", exe])
    if subprocess.run(["qemu-i386", exe, "root-capacity"], timeout=30).returncode:
        raise Failure("PowerMac installer root capacity mismatch")
    packages(folder)
    unified = folder / "unified"
    (unified / "cd0").mkdir(parents=True)
    (unified / "cd0/PPC").symlink_to(folder / "cd0/PPC", target_is_directory=True)
    (unified / "sys").symlink_to(folder / "sys", target_is_directory=True)
    for case in ("unified", "missing_fep"):
        if case == "missing_fep":
            for name in ("BOOT.HFS", "PLAN.BIN"):
                (unified / "cd0" / name).symlink_to(folder / "cd0" / name)
        result = subprocess.run(["qemu-i386", exe, "install", "foreign", "media", ""], cwd=unified,
                                text=True, capture_output=True, timeout=60)
        expected = (FIX / f"powermac_{case}.txt").read_text()
        if result.returncode != 1 or result.stdout != expected:
            raise Failure(f"PowerMac {case} install refusal mismatch: {result.returncode} {result.stdout}")
    expected = (FIX / "powermac_reserve.txt").read_text()
    for medium in ("mounted-apm", "apm"):
        result = subprocess.run(["qemu-i386", exe, "cdinst", medium, "reserve"], cwd=folder,
                                capture_output=True, text=True, timeout=60)
        if medium == "apm":
            expected = expected.split(" (code -1).\n", 1)[0] + " (code -1). Nothing was written.\n"
        if result.returncode != 1 or result.stdout != expected:
            raise Failure(f"cdinst {medium}: reservation refusal transcript or exit mismatch")
    result = subprocess.run(["qemu-i386", exe, "install", "apm", "reserve"], cwd=folder,
                            capture_output=True, text=True, timeout=60)
    if result.returncode != 1 or "could not reserve the installation disk (code -1). Nothing was written." not in result.stdout:
        raise Failure("install reservation refusal transcript or exit mismatch")
    reasons = {
        "absent": "Refused: no HDD found (code -1).",
        "multiple": "Refused: multiple HDDs found (code -17).",
        "identify": "Refused: could not identify or read the installation disk (code -1).",
        "io": "Refused: could not identify or read the installation disk (code -1).",
        "mounted": "Refused: the installation disk is mounted (code -17).",
        "small": "Refused: disk is too small for the area (code -9).",
        "denied": "Disk write not authorized.",
    }
    for medium, reason in reasons.items():
        result = subprocess.run(["qemu-i386", exe, "cdinst", medium, "error"], cwd=folder,
                                capture_output=True, text=True, timeout=60)
        if result.returncode or reason + " Nothing was written." not in result.stdout:
            raise Failure(f"cdinst {medium}: incorrect refusal: {result.stdout}")
    # Corrupt the HFS payload without changing the package extents.
    boot = folder / "cd0/PPC/BOOT.PKG"
    original = boot.read_bytes()
    boot.write_bytes(original[:-1] + bytes([original[-1] ^ 1]))
    result = subprocess.run(["qemu-i386", exe, "cdinst", "blank", "error"], cwd=folder,
                            capture_output=True, text=True, timeout=60)
    if result.returncode or "Refused: could not validate the boot image and plan" not in result.stdout:
        raise Failure(f"cdinst corrupt boot package: {result.stdout}")
    boot.write_bytes(original)
    for command in ("install", "cdinst"):
        for medium, replies in (("foreign", ("cancel", "refuse", "approve", "partition", "rescan", "commit")),
                                ("residue", ("refuse", "approve")), ("blank", ("approve",)),
                                ("io", ("refuse",))):
            for reply in replies:
                result = subprocess.run(["qemu-i386", exe, command, medium, reply], cwd=folder,
                                        capture_output=True, text=True, timeout=60)
                if result.returncode == 3:
                    raise Failure(f"replacement confirmation skipped: rejected image changed ({command} {medium} {reply}) {result.stdout}")
                if result.returncode:
                    raise Failure(f"{command} {medium} {reply}: {result.returncode} {result.stdout}")
                if reply == "refuse" and medium != "io" and "Not erased. Nothing was written." not in result.stdout:
                    raise Failure(f"{command}: missing ERASE refusal")
                if reply == "partition" and result.stdout.count("install: INCOMPLETE: APM readback") != 1:
                    raise Failure(f"{command}: missing partition failure")
                if command == "install" and reply == "commit":
                    if ((folder / "hd0/db/kkc.dic").read_bytes() != b"words" or
                            (folder / "hd0/db/kkc.con").read_bytes() != b"costs"):
                        raise Failure("PowerMac dictionary destination mismatch")
                if reply == "commit":
                    failures = [line for line in result.stdout.splitlines() if "INCOMPLETE:" in line]
                    if (failures != ["install: INCOMPLETE: end reservation (-1)"] or
                            "installation complete" in result.stdout.lower()):
                        raise Failure(f"{command}: incorrect output on COMMIT failure: {failures}")
                warning = ("WARNING: The OS32 area on hd1" if command == "install" else
                           "WARNING: This will format the OS32 area of hd1")
                if medium != "io" and warning not in result.stdout:
                    raise Failure(f"{command}: incorrect confirmation target")
                foreign = medium in ("foreign", "residue")
                if ("Erase hd1's partition table? Type ERASE:" in result.stdout) != (foreign and reply != "cancel"):
                    raise Failure(f"{command} {medium} {reply}: unexpected erase prompt")
                if foreign and "49216-sector disk" not in result.stdout:
                    raise Failure(f"{command}: replacement capacity missing")

    media_cases(folder, exe, "PPC")


def media_cases(folder, exe, machine, original=None):
    """Installation CD layout §3/§5. The directories model the mounted ISO."""
    cd = folder / "cd0"
    own = cd / machine
    other = cd / ("PPC" if machine == "PC98" else "PC98")
    image = folder / "pc98.img"
    media_error = json.loads((FIX / "pc98_cdinst.json").read_text())["media"]["output"]
    old_error = media_error.split("[41]NOT FOUND")[0] + (
        "[41]Refused: This installation CD uses the old layout. "
        "Use the updated installation CD. Nothing was written.\n")

    def run(case, keys, rc, *, changed=False):
        args = ([case, image, "cdinst"] if original is not None else
                ["cdinst", case, "media"])
        result = subprocess.run(["qemu-i386", exe, *args, keys], cwd=folder,
                                text=True, capture_output=True, timeout=60)
        if result.returncode != rc:
            raise Failure(f"{machine} {case}: exit {result.returncode}: {result.stdout}")
        if original is not None and not changed and image.read_bytes() != original:
            raise Failure(f"{machine} {case}: rejected media changed HDD")
        return result.stdout

    def transcript(expected, case="before-hdd"):
        if case == "existing":
            expected = expected.replace("[81]OK", "[c1]already mounted or skipped", 1)
        if run(case, "", 1) != expected:
            raise Failure(f"{machine}: layout refusal transcript mismatch")

    boot = own / "BOOT.PKG"
    good = boot.read_bytes()
    root_boot = cd / "BOOT.PKG"
    root_boot.write_bytes(good)
    own.rename(folder / "saved")
    transcript(old_error)
    transcript(old_error, "existing")
    other.touch()  # A file with a platform name is not a directory.
    transcript(old_error)
    other.unlink()
    root_boot.unlink()
    root_boot.mkdir()
    transcript(media_error)
    root_boot.rmdir()
    root_boot.write_bytes(good)
    other.mkdir()
    (other / "BOOT.PKG").write_bytes(good)
    transcript(media_error)
    mixed_cd = folder / "mixed-cd"
    cd.rename(mixed_cd)
    cd.mkdir()
    (mixed_cd / other.name).rename(other)
    transcript(media_error)
    other.rename(mixed_cd / other.name)
    cd.rmdir()
    mixed_cd.rename(cd)
    (folder / "saved").rename(own)
    boot.unlink()
    transcript(media_error)
    boot.touch()
    transcript(media_error)
    boot.write_bytes(good)
    minimal = own / "MINIMAL.PKG"
    minimal.rename(folder / "minimal")
    missing = run("before-hdd", "3", 1)
    if re.findall(r"missing on CD: (\w+)\.PKG", missing) != ["MINIMAL", "GUI", "NORMAL", "DEBUG"]:
        raise Failure(f"{machine}: missing package order")
    (folder / "minimal").rename(minimal)

    tail = folder / "input.bin"
    tail.write_bytes(bytes(range(251)))
    for name in ("GUI", "NORMAL", "NORMAL2"):
        (own / (name + ".PKG")).write_bytes(build_pkg(name, 1, [
            ("/data/" + ("tail" if name == "NORMAL2" else name) + ".bin", tail)], False, 94))
    for case in ("cancel", "existing"):
        output = run(case, "2\nn", 0)
        listed = re.findall(r"  \[\*\] (.+)", output)
        if (listed != ["BOOT.PKG", "MINIMAL.PKG", "GUI.PKG", "NORMAL.PKG", "NORMAL2.PKG"]
                or "Installation cancelled. Nothing was written." not in output
                or ("already mounted or skipped" in output) != (case == "existing")):
            raise Failure(f"{machine}: listing or cancellation mismatch")
    if machine == "PC98":
        run("success", "2\ny\nERASE\n", 0, changed=True)
        if (folder / "tail.bin").read_bytes() != tail.read_bytes():
            raise Failure("PC98: split package tail mismatch")
    else:
        kept = run("reuse", "1\ny", 0, changed=True)
        if "Partitions kept: 2" not in kept or "Type ERASE:" in kept:
            raise Failure("PowerMac reuse confirmation mismatch")
        output = run("success", "1\ny", 0, changed=True)
        expected = json.loads((FIX / "pc98_cdinst.json").read_text())["success"]["output"]
        if not output.endswith(expected[expected.index("[81]=== Installation Complete"):]):
            raise Failure("PowerMac: completion transcript mismatch")
    split = own / "NORMAL2.PKG"
    split.write_bytes(split.read_bytes()[:4])
    boot.write_bytes(good[:4])
    output = run("before-hdd", "2", 1)
    if "ERROR: BOOT.PKG is not usable." not in output or "NORMAL2.PKG: parse failed" in output:
        raise Failure(f"{machine}: BOOT preflight order")
    boot.write_bytes(good)
    output = run("before-hdd", "2", 1)
    if (f"/cd0/{machine}/NORMAL2.PKG: parse failed" not in output
            or "ERROR: the packages are not usable. Nothing was written." not in output):
        raise Failure(f"{machine}: split package preflight order")


def fd_refusal(folder):
    from tests.infra.ppc_fd_media import FD, extract, segments
    from tests.support.media import PPC_MAKE, make
    # The runner applies its mutation before verify. Build the FD from that tree.
    make(*PPC_MAKE, "IMAGE=powermac", f"PPC_USER_OUT={FD}/user", "fd-media")
    packages(folder)
    elf = FD / "user/cdinst.elf"
    payload = extract(FD / "root.iso", "SBIN/CDINST.BIN")[64:]
    load, = [ph for ph in segments(elf.read_bytes()) if ph[0] == 1]
    if payload != elf.read_bytes()[load[1]:load[1]+load[4]]:
        raise Failure("FD cdinst differs from linked image")
    (folder / "cdinst.raw").write_bytes(payload)
    cross = Path(os.getenv("PPC_CROSS_DIR", Path.home() / "opt/cross-ppc")) / "bin"
    symbols = subprocess.check_output([cross / "powerpc-elf-nm", elf], text=True)
    entry, = [line.split()[0] for line in symbols.splitlines() if line.endswith(" T main")]
    asm = folder / "media.S"
    asm.write_text(f''' .section .installer,"awx"
.incbin "cdinst.raw"
.space {load[5]-len(payload)}
.section .rodata
.global boot_pkg, boot_end, minimal_pkg, minimal_end
boot_pkg: .incbin "cd0/PPC/BOOT.PKG"
boot_end:
minimal_pkg: .incbin "cd0/PPC/MINIMAL.PKG"
minimal_end:
''')
    subprocess.run([cross / "powerpc-elf-gcc", "-O2", "-msdata=none", "-nostartfiles",
                    "-I" + str(ROOT), "-I" + str(ROOT / "sdk/include/os32"),
                    "-I" + str(ROOT / "sys/include"), "-I" + str(ROOT / "sys/platform/powermac"),
                    f"-Wl,--section-start=.installer={load[2]:#x},--defsym,fd_cdinst=0x{entry}",
                    "-Wl,-Ttext=0x1000000,-e,_start", FIX / "fd_refusal.c", asm,
                    "-o", "fd-refusal"], cwd=folder, check=True)
    rc = subprocess.run(["qemu-ppc", "./fd-refusal"], cwd=folder, timeout=60).returncode
    if rc == 3:
        raise Failure("FD replacement confirmation skipped: rejected image changed")
    if rc:
        raise Failure(f"FD refusal failed: {rc}")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        if config == "powermac":
            fd_refusal(folder)
            host = folder / "host"
            host.mkdir()
            return powermac(host)
        mac = folder / "mac"
        mac.mkdir()
        powermac(mac)
        pc98(folder)
        pc98_wrapper(folder)
        management(folder)


if __name__ == "__main__":
    main(lambda config: None, verify)
