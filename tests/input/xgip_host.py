import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "xgip"
        subprocess.run([cc, "-ffreestanding", "-fno-builtin", "-nostdlib", "-static",
                        "-D__cdecl=", "-ffunction-sections", "-Wl,--gc-sections",
                        "-I.", "-Isys/include", "-Isys/kern", "-Isdk/include/os32",
                        "sys/kern/kstring_c.c", fixture / "entry.S", fixture / "xgip.c",
                        "-o", exe], check=True)
        run = subprocess.run(["qemu-i386", exe])
        if run.returncode:
            raise Failure(f"xgip assertion {run.returncode} failed")


if __name__ == "__main__":
    main(lambda config: None, verify)
