"""Check the same machine.cfg against three CPU power policies."""
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make, require
from tests.support.ppc_vm import guest
from tests.system.ppc_boot import DOZE, DPM, NAP, PVR, SLEEP


def verify():
    out = Path(os.environ["OS32_VERIFY_OUT"])
    cfg = out / "machine.cfg"
    cfg.write_text("ppc7450.nap=1\n")
    template = out / "template.json"
    manifest = json.loads(Path("build/ppc-ram-root.json").read_text())
    manifest["/etc/machine.cfg"] = str(cfg)
    template.write_text(json.dumps(manifest))
    make(*PPC_MAKE, "IMAGE=powermac", f"KB_OUT={out}", f"ROOT_MANIFEST={template}", "all", "private-iso")
    for cpu, version in {**PVR, "7450": 0x8000}.items():
        directory = Path("evidence") / cpu / "configured"
        with guest(out / "boot.iso", cpu, directory, devices=["-nic", "none"],
                   deadline=time.monotonic() + 40) as vm:
            vm.wait(lambda output: None if re.search(r"^MACHCFG HID0 .*\n", output, re.M)
                    else "MACHCFG HID0")
        output = (directory / "boot-serial.log").read_text(errors="replace")
        policy = re.search(r"^MACHCFG powermac cpu=0x([\da-fA-F]+) seed=\w+ file=ok perf=\S+ nap=(\S+)$", output, re.M)
        hid = re.search(r"^MACHCFG HID0 pvr=0x([\da-fA-F]+) hid0=0x([\da-fA-F]+) nap=(\d+)$", output, re.M)
        enabled = cpu == "7450"
        if not policy or not hid or int(policy[1], 16) >> 16 != version or int(hid[1], 16) >> 16 != version:
            raise Failure(f"{cpu}: missing configured guest diagnostics")
        bits = int(hid[2], 16) & (DOZE | NAP | SLEEP | DPM)
        if (policy[2] != ("1/file" if enabled else "0/n-a") or int(hid[3]) != enabled
                or bits != (DPM | (NAP if enabled else DOZE))):
            raise Failure(f"{cpu}: configured NAP mismatch: {policy[0]} / {hid[0]}")
        print(cpu, policy[0], hid[0])


if __name__ == "__main__":
    try:
        if sys.argv[2] == "build":
            require(Path("build/ppc-ram-root.json"))
        else:
            verify()
    except (Failure, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
    except OSError as exc:
        print(exc)
        sys.exit(2)
