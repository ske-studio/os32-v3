import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.host_compile import build_probe
from tests.support.media import Failure, main


def verify(config):
    ppc = config == "powermac"
    prefix = "powerpc" if ppc else "i386"
    cc = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"]) / "bin" / (prefix + "-elf-gcc")
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "pad"
        build_probe(cc, ["-ffreestanding", "-fno-builtin", "-nostdlib", "-static",
                        "-D__cdecl=", "-ffunction-sections", "-Wl,--gc-sections",
                        *(["-msdata=none", "-msoft-float"] if ppc else []),
                        "-I" + str(fixture), "-Isys/include", "-Isys/hal/input", "-Isys/kern",
                        "-Isdk/include/os32", "-Isys/platform/" + config,
                        "-Isys/arch/" + ("ppc" if ppc else "x86")],
                        ["sys/hal/input/pad2_core.c", "sys/hal/input/in2_ring.c",
                        "sys/hal/input/in2_export.c", "sys/kapi/kapi_in2.c", "sys/kern/kstring_c.c",
                        fixture / "entry.S", fixture / "pad.c"], exe)
        run = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe])
        if run.returncode:
            raise Failure(f"pad assertion {run.returncode} failed")


if __name__ == "__main__":
    main(lambda config: None, verify)
