"""Exercise format and ext2 on a disposable USB drive through the test shell.

The install CD root has no usbstor.mod, so this uses the link-sh image."""
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, ppc_build, ppc_output
from tests.support.ppc_vm import guest
from tests.system.ext2_format_shell import command, wait_shell


def build(config):
    ppc_build(config)
    (ppc_output(config) / "usb-marker").write_text("usbcheck")


def verify(config):
    folder = ppc_output(config)
    disk = folder / "usb-ext2.img"
    with disk.open("wb") as drive:
        drive.truncate(8 * 1024 * 1024)
    devices = ["-icount", "shift=auto", "-nic", "none", "-usb", "-device", "usb-kbd",
               "-drive", f"if=none,id=stick,format=raw,cache=writethrough,file={disk}",
               "-device", "usb-storage,drive=stick"]
    with guest(folder / "boot.iso", "7450", Path("evidence/7450/usb-ext2"),
               devices=devices, deadline=time.monotonic() + 240) as vm:
        wait_shell(vm)
        command(vm, "format ud0", ("Format complete.",), confirm="Type 'yes' to format ud0")
        command(vm, "mount /u ud0 ext2", ())
        marker = (folder / "usb-marker").read_text()
        command(vm, f"echo {marker} > /u/probe", ())
        command(vm, "format ud0", ("device busy or reservation unavailable (-17)",))
        command(vm, "cat /u/probe", ("usbcheck",))
        command(vm, "umount /u", ())
    subprocess.run(["e2fsck", "-fn", disk], check=True)
    if subprocess.check_output(["debugfs", "-R", "cat /probe", disk]).strip() != b"usbcheck":
        raise Failure("USB image contents")


if __name__ == "__main__":
    main(build, verify)
