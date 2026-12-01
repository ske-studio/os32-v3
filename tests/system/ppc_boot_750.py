"""Observe the unsupported CPU verdict at the product's Open Firmware entry."""
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC, PPC_MAKE, make, require
from tests.support.ppc_vm import guest


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    make(*PPC_MAKE, *PPC[config][0], f"KB_OUT={out}", "all", "private-iso")
    nm = Path(os.getenv("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")) / "bin/powerpc-elf-nm"
    symbols = subprocess.check_output([nm, out / "PPCKERN.ELF"], text=True)
    stop = re.search(r"^(\w+) \w ppc_stop_loop$", symbols, re.M)
    if not stop:
        raise OSError("missing ppc_stop_loop symbol")
    directory = Path("evidence/750") / config
    deadline = time.monotonic() + 40
    # -nographic routes OpenBIOS stdout to the captured first serial port.
    with guest(out / "boot.iso", "750", directory, devices=["-nic", "none", "-nographic"],
               deadline=deadline) as vm:
        while time.monotonic() < deadline:
            regs = vm.command("human-monitor-command", deadline, **{"command-line": "info registers"})
            lines = (directory / "boot-serial.log").read_text(errors="replace").splitlines()
            if "TAKEOVER" in lines:
                raise Failure("750 passed CPU guard: TAKEOVER")
            if re.search(r"\bNIP " + stop[1] + r"\b", regs):
                if lines.count("FAIL:KB:CPU") != 1:
                    raise Failure("750 passed CPU guard: wrong stop diagnostic")
                print(f"750/{config} stopped at {stop[1]} with one FAIL:KB:CPU")
                return
            time.sleep(.1)
        raise Failure("750 did not reach stop loop")


if __name__ == "__main__":
    try:
        if sys.argv[2] == "build":
            require(Path("sys/platform/powermac/kernel_boot.c"))
        else:
            verify(sys.argv[1])
    except (Failure, subprocess.CalledProcessError) as exc:
        sys.exit(str(exc))
    except OSError as exc:
        print(exc)
        sys.exit(2)
