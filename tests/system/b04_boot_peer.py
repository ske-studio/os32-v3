"""Exercise the boot maintenance callback through the mounted /host."""
from pathlib import Path
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make, ppc_output
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest


def build(config):
    make(*PPC_MAKE, f"IMAGE={config}", "all", "private-iso")
    return ppc_output(config) / "boot.iso"


def verify(iso):
    directory = Path("evidence/7450/boot-peer")
    root = directory / "root"
    (root / "write").mkdir(parents=True, exist_ok=True)
    with network() as (io, devices), guest(iso, "7450", directory,
            devices=devices, deadline=time.monotonic()+150, allow_reboot=True) as vm:
        vm.network = io
        with peer(vm, root) as op:
            op.enabled = False
            vm.wait(lambda text: None if "Loading /sys/shell.bin" in text else "shell")
            op.agent.allow_write = ("write",)
            op.enabled = True
            boot = None
            for attempt in range(2):
                if attempt:
                    vm.deadline = time.monotonic()+150
                    op.submit("reboot", vm.deadline)
                op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui"
                        and op.operator.ready["boot"] != boot, vm.deadline, "missing new shell READY")
                previous_boot = boot
                boot = op.operator.ready["boot"]

                def command(line, payload):
                    rid, gen = op.submit(line, vm.deadline)
                    result = op.expect_once(rid, gen, payload, vm.deadline)
                    if result["state"] != "done" or result["drop"]:
                        raise Failure("incomplete " + line)

                if attempt:
                    command("cat /host/write/pass0", previous_boot.encode() + b"\n")
                name = f"write/pass{attempt}"
                command(f"echo {boot} > /host/{name}", b"")
                payload = boot.encode() + b"\n"
                if (root / name).read_bytes() != payload:
                    raise Failure("saved bytes mismatch")
                command(f"cat /host/{name}", payload)
                print("boot", boot, "/host readback", flush=True)


if __name__ == "__main__":
    try:
        if sys.argv[2] == "verify":
            verify(build(sys.argv[1]))
    except Failure as exc:
        print(exc)
        sys.exit(1)
    except OSError as exc:
        print(exc)
        sys.exit(2)
