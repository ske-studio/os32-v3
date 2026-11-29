"""Exercise the PowerMac loader with synthetic big-endian files and OF handles."""
import os
from pathlib import Path
import select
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
    loader = OUT / "hdd/LOADER.ELF"
    make("ARCH=ppc", "PLATFORM=powermac", f"KB_OUT={OUT}", str(loader))
    cd = OUT / "cd"
    cd.mkdir(exist_ok=True)
    (cd / "LOADER.ELF").write_bytes(loader.read_bytes())
    subprocess.run([TOOLS / "powerpc-elf-gcc", "-O2", "-ffreestanding", "-msdata=none",
                    "-msoft-float", "-nostdlib", "-no-pie", "-Isys/arch/ppc", f"-I{PM}",
                    f"-Wl,-T,{FIXTURE}/cd.ld", FIXTURE / "cd_entry.c", "sys/arch/ppc/ofw_note.S",
                    "-o", cd / "PPCKERN.ELF"], check=True)
    subprocess.run(["genisoimage", "-quiet", "-hfs", "-r", "-part", "-no-desktop",
                    "-o", OUT / "cd.iso", cd], check=True)


def boot_cd():
    args = ["qemu-system-ppc", "-M", "mac99,via=pmu", "-cpu", "7400", "-m", "128M",
            "-nographic", "-monitor", "none", "-serial", "stdio", "-nic", "none",
            "-cdrom", OUT / "cd.iso", "-boot", "d", "-prom-env", r"boot-device=cd:,\LOADER.ELF"]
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
                    if b"CD second image entered" in log and b"OS32 CD loader:" in log:
                        return
            raise Failure("CD entry missing: " + log.decode(errors="replace"))
        finally:
            guest.kill()


def verify(config):
    with tempfile.TemporaryDirectory() as temp:
        elf = Path(temp) / "client"
        subprocess.run([TOOLS / "powerpc-elf-gcc", "-O2", "-ffreestanding", "-fno-builtin",
                        "-msdata=none", "-nostdlib", "-static", "-no-pie", "-mcpu=7400", "-mno-altivec", "-msoft-float",
                        "-Isys/include", "-Isys/kern", "-Isys/arch/ppc", f"-I{PM}",
                        f"-Wl,-T,{FIXTURE}/client.ld", FIXTURE / "client.c", PM / "of_loader.c",
                        "sys/kern/kstring.c", "sys/kern/kstring_c.c", "-o", elf], check=True)
        result = subprocess.run(["qemu-ppc", elf], timeout=8)
        cases = ["CD image or BSS", "HDD handoff", "overlapping LOADs", "oversized memsz",
                 "truncated root", "second claim cleanup", "identity translation", "network selection"]
        if result.returncode:
            code = result.returncode
            raise Failure(cases[code-1] if 1 <= code <= len(cases) else f"loader exit {code}")
        asm = subprocess.check_output([TOOLS / "powerpc-elf-objdump", "-d", elf], text=True)
        if not all(f"\t{name}" in asm for name in ("dcbst", "icbi", "isync")):
            raise Failure("missing cache publication")

    boot_cd()


if __name__ == "__main__":
    main(build, verify)
