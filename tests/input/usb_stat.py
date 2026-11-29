"""Exercise the kdebug OHCI snapshot with present, detached and dead devices."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def check(config):
    contract = "sys/include/usb_stat_contract.h"
    deps = subprocess.check_output(["make", "-s", "--no-print-directory", "-f", "-",
                                    "usb-stat-deps"], text=True, input=(
        "include build/programs.mk\nusb-stat-deps:\n\t@echo $(SHELL_DEPS)\n"))
    if contract not in deps.split():
        raise Failure("USB shell contract dependency")
    for plan in ("docs/tasks/realhw/TASK_USB.md", "docs/decisions/INPUT_HAL_DESIGN.md"):
        content = Path(plan).read_text()
        if "usb_stat_get" in content or "USB-STAT-1" not in content or "usbstat" not in content:
            raise Failure("USB status acceptance plan")
    fixture = Path("tests/support/fixtures/input_policy")
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "usbstat"
        # The product HC has no diagnostic counter. Compile its completion path
        # separately so a leaked counter access is caught even without kdebug.
        off = subprocess.run([cc, "-ffreestanding", "-I.", "-Isys/include",
                              "-c", "sys/dev/usb/usb_xfer.c", "-o", Path(tmp) / "off.o"])
        if off.returncode:
            raise Failure("USB product completion path")
        subprocess.run([cc, "-DUSB_STAT_DIAG", "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-ffunction-sections", "-Wl,--gc-sections", "-I.", "-Isys/include", "-Isdk/include/os32",
                        fixture / "entry.S", fixture / "usb_stat.c",
                        "sys/dev/usb/usb_xfer.c", "-o", exe], check=True)
        if subprocess.run(["qemu-i386", exe]).returncode:
            raise Failure("USB status snapshot")


if __name__ == "__main__":
    main(lambda config: None, check)
