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
    # Resident forwarders and module definitions live in separate images.
    with tempfile.TemporaryDirectory() as tmp:
        for name, files in [
            ("usb_bulk", ["usb_xfer", "ohci_sched", "ohci_done", "ohci_unlink", "ohci_dmamem"]),
            ("usb_wait", ["usb_parts"]),
        ]:
            exe = Path(tmp) / name
            subprocess.run([cc, "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                            "-ffunction-sections", "-Wl,--gc-sections", "-I.", "-Isys/include",
                            "-Isys/arch/x86", "-Isdk/include/os32", "-Isys/kern",
                            fixture / "entry.S", fixture / (name + ".c"), "sys/kern/kstring_c.c",
                            *(usb / (f + ".c") for f in files), "-o", exe], check=True)
            subprocess.run(["qemu-i386", exe], check=True, timeout=5)


if __name__ == "__main__":
    main(lambda config: None, verify)
