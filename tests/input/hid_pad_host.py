"""Exercise the HID pad class with synthetic descriptors and a USB transport stub."""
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
    usb = Path("sys/dev/usb")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe"
        subprocess.run([cc, "-Os", "-Wall", "-Werror", "-ffreestanding", "-nostdlib",
                        "-static", "-D__cdecl=", "-ffunction-sections", "-Wl,--gc-sections",
                        "-I.", "-Isys/include", "-Isys/kern", "-Isdk/include/os32",
                        "-Isys/arch/x86", "sys/kern/kstring_c.c", fixture / "entry.S",
                        fixture / "hid_pad.c", usb / "hid_pad.c", usb / "hid_report.c",
                        usb / "hidpad_body.c", usb / "pad2_map.c", "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc == 20:
            raise Failure("hat neutral")
        if rc in (21, 22):
            raise Failure("report ID retention")
        if rc:
            raise Failure(f"HID pad case {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
