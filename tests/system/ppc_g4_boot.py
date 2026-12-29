"""期待の出所: PPC_KBOOT_DESIGN §4 の任意の ESCC と FB 窓。"""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import _compiler
from tests.support.media import main

PM = Path("sys/platform/powermac")


def verify(config):
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "g4"
    for failure in range(4):
        subprocess.run([*_compiler(True), "-fdata-sections", "-flto", "-D__cdecl=",
                        "-DPPC_CPU_HOST_TEST", "-DKBOOT_SH=1", f"-DFAILURE={failure}",
                        "-iquote", ".", "-iquote", "sys/include", "-iquote", "sys/arch/ppc",
                        "-I", PM, "-iquote", "sys/kern", "-iquote", "sys/kern/init",
                        "-iquote", "sys/kern/mm", "-iquote", "include", "-iquote", "sdk/include/os32",
                        "tests/support/fixtures/ppc_g4.c", "sys/kern/kstring_c.c",
                        *(PM / (unit + ".c") for unit in ("kernel_boot", "escc_port", "rh_observe")),
                        "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], timeout=10, check=True)

    boot = exe.with_name("g4_irq_boot")
    subprocess.run([*_compiler(True), "-D__cdecl=", "-DPPC_CPU_HOST_TEST",
                    "-iquote", ".", "-iquote", "sys/include", "-iquote", "sys/arch/ppc",
                    "-I", PM, "-iquote", "sys/kern", "-iquote", "sys/kern/init",
                    "-iquote", "sys/kern/mm", "-iquote", "include", "-iquote", "sdk/include/os32",
                    "tests/support/fixtures/ppc_irq_boot.c", "sys/kern/kstring_c.c",
                    PM / "irq_boot.c", "-o", boot], check=True)
    subprocess.run(["qemu-i386", boot], timeout=10, check=True)

    irq = exe.with_name("g4_irq")
    subprocess.run([*_compiler(True), "-D__cdecl=", "-DPM_MPIC_HOST_TEST",
                    "-iquote", ".", "-iquote", "sys/include", "-iquote", "sys/arch/ppc",
                    "-I", PM, "-iquote", "sys/kern/irq", "-iquote", "include",
                    "-iquote", "sdk/include/os32", "tests/support/fixtures/ppc_irq.c",
                    "sys/kern/irq/irq.c", "sys/kern/irq/irq_math.c", PM / "mpic.c",
                    "-o", irq], check=True)
    subprocess.run(["qemu-i386", irq], timeout=10, check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
