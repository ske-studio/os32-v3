"""Read a second ISO on a USB BOT CD drive from the PowerMac test shell.

The install CD root has no usbstor.mod, so this uses the link-sh image."""
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, ppc_build, ppc_output
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest, missing_shell_marker
from tests.system.ppc_product_rshell import command


def build(config):
    ppc_build(config)
    (ppc_output(config) / "USB.TXT").write_bytes(b"OS32 USB CD\n")


def verify(config):
    folder = ppc_output(config)
    marker = folder / "USB.TXT"
    disc = folder / "usb.iso"
    subprocess.run(["xorriso", "-as", "mkisofs", "-o", str(disc), str(marker)], check=True)
    directory = Path("evidence/7450/usb-cd")
    with network() as (io, devices):
        devices.extend(["-drive", f"if=none,id=disc,media=cdrom,format=raw,readonly=on,file={disc}",
                        "-device", "usb-bot,id=bot", "-device", "scsi-cd,bus=bot.0,drive=disc"])
        with guest(folder / "boot.iso", "7450", directory, devices=devices,
                   deadline=time.monotonic() + 150) as vm:
            vm.wait(missing_shell_marker)
            vm.network = io
            with peer(vm, directory) as op:
                op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui",
                        time.monotonic() + 30, "missing cui READY")
                for label, line, expected in (("mount", "mount /cd1 cd1 iso9660", b""),
                                              ("ls", "ls /cd1", b"USB.TXT"),
                                              ("cat", "cat /cd1/USB.TXT", b"OS32 USB CD\n")):
                    rc, data = command(op, line, directory, label)
                    if rc or expected not in data:
                        raise Failure(f"{line} failed ({rc}): {data!r}")


if __name__ == "__main__":
    main(build, verify)
