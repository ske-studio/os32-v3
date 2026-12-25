"""PowerMac FD delivery shape and embedded rescue environment (FD boot §6)."""
import os
from pathlib import Path
import struct
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, main, make

sys.path.insert(0, str(Path("tools/ppc").resolve()))
from root_lz4_inventory import measure
from root_lz4_layout import segments

FD = Path("build/out/ppc-powermac-fd")


def build(config):
    make(*PPC_MAKE, "IMAGE=powermac", "fd-media")


def extract(image, name):
    return subprocess.check_output(["isoinfo", "-i", image, "-x", "/" + name + ";1"])


def verify(config):
    # Repackage both inputs even when a restored mutation has an older mtime.
    (FD / "LOADER.ELF").unlink(missing_ok=True)
    (FD / "root-input.iso").unlink(missing_ok=True)
    build(config)
    loader = (FD / "LOADER.ELF").read_bytes()
    if len(loader) > 128 * 1024:
        raise Failure("loader exceeds 128 KiB delivery budget")
    ph = segments(loader)
    loads = [p for p in ph if p[0] == 1]
    note = struct.pack(">III8s5I", 8, 20, 0x1275, b"PowerPC", 0, *([0xffffffff] * 4))
    notes = [loader[p[1]:p[1]+p[4]] for p in ph if p[0] == 4]
    if (struct.unpack_from(">HH", loader, 16) != (2, 20) or len(loads) != 1
            or loads[0][2:4] != (0x20000, 0x20000) or loads[0][5] >= 65536
            or struct.unpack_from(">I", loader, 24)[0] != 0x20000 or notes != [note]):
        raise Failure("unexpected OF loader ELF")
    kernel = FD / "PPCKERN.ELF"
    for file in (kernel, FD / "LOADER.ELF"):
        if extract(FD / "fd.iso", file.name) != file.read_bytes():
            raise Failure(f"FD distribution mismatch: {file.name}")
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc"))
    nm = cross / "bin/powerpc-elf-nm"
    if not measure(kernel, nm)["frame"]:
        raise Failure("missing embedded rescue root")
    root = FD / "root.iso"
    for name in ("SYS/SHELL.BIN", "SBIN/INSTALL.BIN", "SBIN/CDINST.BIN", "SBIN/FSCK.BIN", "SBIN/FDISK.BIN",
                 "SYS/LICENSES/FDISK.TXT",
                 "SYS/LICENSES/UTILS.LZ4", "ETC/SYSTEM.CFG"):
        if not extract(root, name):
            raise Failure(f"missing rescue dependency {name}")
    if extract(root, "ETC/NETCD.CFG").splitlines() != [b"NETCD=install"]:
        raise Failure("missing install alias")
    shell = FD / "user/shell.bin"
    disassembly = subprocess.check_output(
        [cross / "bin/powerpc-elf-objdump", "-d", shell.with_suffix(".elf")], text=True)
    if extract(root, "SYS/SHELL.BIN") != shell.read_bytes() or not any(
            line.split()[-3:-2] == ["bl"] and line.endswith(" <rsh_lan_poll>")
            for line in disassembly.splitlines()):
        raise Failure("missing resident rshell link")
    entries = subprocess.check_output(["isoinfo", "-i", root, "-f"], text=True).splitlines()
    if "/BIN/GFXDIAG.BIN;1" in entries:
        raise Failure("unexpected rescue gfxdiag")
    if "/BOOT/USBSTOR.MOD;1" in entries:
        raise Failure("unexpected rescue usbstor")
    if "/BOOT/OPNA.MOD;1" in entries:
        raise Failure("unexpected rescue OPNA")
    if "/BOOT/KDEBUG.BIN;1" in entries:
        raise Failure("unexpected rescue kdebug")
    names = {line.split()[-1] for line in subprocess.check_output([nm, kernel], text=True).splitlines()}
    required = {"pm_hostfs_boot", "sfs_persistent_start", "platform_reset", "sfs_link_poll"}
    if required - names or "services_boot" in names or extract(root, "BOOT/FEP.MOD"):
        raise Failure("incorrect rescue kernel or module selection")


if __name__ == "__main__":
    main(build, verify)
