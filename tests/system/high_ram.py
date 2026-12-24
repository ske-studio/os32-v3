"""PPC_HIGH_RAM_DESIGN §7. Exercise boot accounting with synthetic holes."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import _compiler
from tests.support.media import main


def verify(config):
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "high_ram"
    subprocess.run([*_compiler(True), "-D__cdecl=", "-I.", "-Isys/include", "-Isys/kern",
                    "-Isys/kern/mm", "-Isys/platform/pc98", "-Isys/arch/x86", "-Iinclude",
                    "-Isdk/include/os32", "tests/support/fixtures/high_ram.c",
                    "sys/kern/mm/physmem.c", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=10)


    subprocess.run([*_compiler(True), "-D__cdecl=", "-DPPC_CPU_HOST_TEST", "-I.",
                    "-Isys/include", "-Isys/platform/powermac", "-Isys/arch/ppc",
                    "-Isys/kern", "-Isys/kern/mm", "-Iinclude", "-Isdk/include/os32",
                    "tests/support/fixtures/ppc_high.c", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=10)


if __name__ == "__main__":
    main(lambda config: None, verify)
