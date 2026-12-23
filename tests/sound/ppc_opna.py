"""Compare the OPNA module input archives on the same captured writes."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.opna_sample_clock import FIXTURE, timestamps
from tests.support.media import Failure, main, make, run
from tools.ppc.kboot_audit import forbidden

OUT = Path("build/out/opna")
PPC = OUT / "ppc/target"
X86 = OUT / "kernel/target"


def verify(config):
    make(str((X86 / "layout.ok").resolve()))
    elf = Path("build/out/ppc-powermac/opna/opna.elf")
    make("ARCH=ppc", "PLATFORM=powermac", str(elf))
    cross = Path(os.environ.get("PPC_CROSS_DIR", Path.home() / "opt/cross-ppc")) / "bin"
    archive = PPC / "powerpc-os32-kernel/release/libos32_opna.a"
    count, problems = forbidden(str(cross / "powerpc-elf-objdump"), str(elf))
    if not count or problems:
        raise Failure(f"OPNA instructions: {count}, {problems[:3]}")
    with tempfile.TemporaryDirectory() as tmp:
        rows = Path(tmp) / "rows.bin"
        rows.write_bytes(timestamps(1, False))
        binary = Path(tmp) / "render"

        def render(cpu, cc, lib, *flags):
            run(cc, "-DGUEST", "-Os", "-ffunction-sections", "-I.", *flags,
                "-Wl,--gc-sections,-e,_start,-z,noexecstack", f'-DFRAME_ROWS="{rows}"',
                FIXTURE / "clock_pcm.c", lib, "-o", binary)
            return subprocess.check_output(["qemu-" + cpu, binary], timeout=60)

        x86 = render("i386", Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin/i386-elf-gcc",
                     X86 / "i386-os32-opna-kernel/release/libos32_opna.a",
                     "-nostartfiles", "-march=i386")
        ppc = render("ppc", cross / "powerpc-elf-gcc", archive,
                     "-nostdlib", "-mcpu=750", "-msoft-float", "-msdata=none")
        if len(x86) != 220500 * 4 or not any(x86) or x86 != ppc:
            raise Failure("sampl1 PCM differs")
        print(f"sampl1: {len(ppc)} identical bytes, {count} PPC instructions")


if __name__ == "__main__":
    main(lambda config: None, verify)
