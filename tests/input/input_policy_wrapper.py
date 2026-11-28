"""Run the same v92 client against a recording KernelAPI on both guest ABIs."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    ppc = config == "link-sh"
    arch = "powerpc" if ppc else "i386"
    cc = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"]) / "bin" / (arch + "-elf-gcc")
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "wrapper"
        subprocess.run([cc, "-std=c89", "-Werror", "-ffreestanding", "-fno-pie",
                        "-nostdlib", "-static", "-Isdk/include/os32", "-Iuserland/lib/input",
                        *(["-msdata=none", "-msoft-float", "-D__cdecl="] if ppc else []),
                        fixture / "wrapper.c", fixture / "entry.S", "-o", exe], check=True)
        rc = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"policy forwarding mismatch (probe {rc})")


if __name__ == "__main__":
    main(lambda config: None, verify)
