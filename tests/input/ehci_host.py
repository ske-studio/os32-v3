import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    fixture = Path("tests/support/fixtures/input_policy")
    usb = Path("sys/dev/usb")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "ehci"
        # The fixture includes init and unlink to model MMIO write side effects.
        files = ["usb_xfer", "ehci_body", "ehci_dmamem", "ehci_sched", "ehci_done", "ehci_roothub"]
        subprocess.run([cc, "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-ffunction-sections", "-Wl,--gc-sections", "-I.", "-Isys/include",
                        "-Isys/arch/x86", "-Isdk/include/os32", "-Isys/kern",
                        fixture / "entry.S", fixture / "ehci.c", "sys/kern/kstring_c.c",
                        *(usb / (f + ".c") for f in files), "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True, timeout=5)


if __name__ == "__main__":
    main(lambda config: None, verify)
