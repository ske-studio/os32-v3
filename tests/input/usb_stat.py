"""Exercise the kdebug OHCI snapshot with present, detached and dead devices."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def check(config):
    fixture = Path("tests/support/fixtures/input_policy")
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "usbstat"
        subprocess.run([cc, "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-ffunction-sections", "-Wl,--gc-sections", "-I.", "-Isys/include", "-Isdk/include/os32",
                        fixture / "entry.S", fixture / "usb_stat.c",
                        "sys/dev/usb/usb_xfer.c", "-o", exe], check=True)
        if subprocess.run(["qemu-i386", exe]).returncode:
            raise Failure("USB status snapshot")


if __name__ == "__main__":
    main(lambda config: None, check)
