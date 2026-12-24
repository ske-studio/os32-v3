"""Exercise the PowerMac loader with synthetic big-endian files and OF handles."""
# 期待の出所: 本線 sol 6add114 第 1 回 P2
import os
from pathlib import Path
import select
import struct
import subprocess
import time
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make

FIXTURE = Path("tests/support/fixtures/of_loader")
PM = Path("sys/platform/powermac")
TOOLS = Path(os.environ.get("PPC_CROSS_DIR", Path.home() / "opt/cross-ppc")) / "bin"


OUT = Path("build/out/loader-check")


def build(config):
    cd = OUT / "cd"
    cd.mkdir(parents=True, exist_ok=True)
    subprocess.run([TOOLS / "powerpc-elf-gcc", "-O2", "-ffreestanding", "-msdata=none",
                    "-msoft-float", "-nostdlib", "-no-pie", "-Isys/arch/ppc", f"-I{PM}",
                    f"-Wl,-T,{FIXTURE}/cd.ld", FIXTURE / "cd_entry.c", "sys/arch/ppc/ofw_note.S",
                    "-o", cd / "PPCKERN.ELF"], check=True)


def cd_images():
    # Include the current entry assembly when checking an after-build mutation.
    loader = OUT / "hdd/LOADER.ELF"
    make("ARCH=ppc", "PLATFORM=powermac", f"KB_OUT={OUT}", str(loader))
    cd = OUT / "cd"
    (cd / "LOADER.ELF").write_bytes(loader.read_bytes())
    second = (cd / "PPCKERN.ELF").read_bytes()
    phoff, = struct.unpack_from(">I", second, 28)
    phsize, phnum = struct.unpack_from(">HH", second, 42)
    loads = [struct.unpack_from(">8I", second, phoff + i * phsize) for i in range(phnum)]
    root, = [ph for ph in loads if ph[0] == 1 and ph[6] == 4]
    short = OUT / "short"
    short.mkdir(exist_ok=True)
    (short / "PPCKERN.ELF").write_bytes(second[:root[1] + root[4] - 1])
    (short / "LOADER.ELF").write_bytes(loader.read_bytes())
    for directory in (cd, short):
        subprocess.run(["genisoimage", "-quiet", "-hfs", "-r", "-part", "-no-desktop",
                        "-o", directory.with_suffix(".iso"), directory], check=True)


def boot_cd(image, first, last, failure, memory="128M"):
    args = ["qemu-system-ppc", "-M", "mac99,via=pmu", "-cpu", "7400", "-m", memory,
            "-nographic", "-monitor", "none", "-serial", "stdio", "-nic", "none",
            "-cdrom", image, "-boot", "d", "-prom-env", r"boot-device=cd:,\LOADER.ELF"]
    with subprocess.Popen(args, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                          stderr=subprocess.STDOUT) as guest:
        try:
            deadline = time.monotonic() + 120
            log = bytearray()
            while time.monotonic() < deadline:
                if select.select([guest.stdout], [], [], max(0, deadline-time.monotonic()))[0]:
                    chunk = os.read(guest.stdout.fileno(), 4096)
                    if not chunk:
                        break
                    log.extend(chunk)
                    if first in log and last in log.partition(first)[2]:
                        return
            raise Failure(failure + ": " + log.decode(errors="replace"))
        finally:
            guest.kill()


def verify(config):
    with tempfile.TemporaryDirectory() as temp:
        elf = Path(temp) / "client"
        subprocess.run([TOOLS / "powerpc-elf-gcc", "-O2", "-ffreestanding", "-fno-builtin",
                        "-msdata=none", "-nostdlib", "-static", "-no-pie", "-mcpu=7400", "-mno-altivec", "-msoft-float",
                        "-I.", "-Isys/include", "-Isys/kern", "-Isys/arch/ppc", f"-I{PM}",
                        f"-Wl,-T,{FIXTURE}/client.ld", FIXTURE / "client.c", PM / "of_loader.c", PM / "product_boot.c",
                        "sys/kern/kstring.c", "sys/kern/kstring_c.c", "-o", elf], check=True)
        result = subprocess.run(["qemu-ppc", elf], timeout=8)
        cases = ["CD image or BSS", "HDD handoff", "overlapping LOADs", "oversized memsz",
                 "truncated root", "second claim cleanup", "identity translation", "network selection",
                 "short entry", "second claim address", "duplicate LOAD address", "header entry LOAD",
                 "ext2 handoff", "invalid ext2 ELF", "ext2 read failure", "no whole-disk open"]
        if result.returncode:
            code = result.returncode
            raise Failure(cases[code-1] if 1 <= code <= len(cases) else f"loader exit {code}")
        asm = subprocess.check_output([TOOLS / "powerpc-elf-objdump", "-d", elf], text=True)
        if not all(f"\t{name}" in asm for name in ("dcbst", "icbi", "isync")):
            raise Failure("missing cache publication")

    cd_images()
    boot_cd(OUT / "cd.iso", b"OS32 CD loader:", b"CD second image entered", "CD entry missing")
    boot_cd(OUT / "short.iso", b"PPCKERN.ELF: short LOAD", b"0 > ", "OF prompt missing")


if __name__ == "__main__":
    main(build, verify)
