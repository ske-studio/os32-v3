"""Exercise the boot maintenance callback through LOG and the mounted /host."""
from pathlib import Path
import os
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, make, ppc_output
from tests.support.ppc_fixture import PM, edit
from tests.support.ppc_peer import network, peer
from tests.support.ppc_vm import guest


def build(config):
    directory = Path(os.environ["OS32_VERIFY_OUT"])
    # Supply a bounded yielding foreground program through the fixture build slot.
    app = directory / "yield.c"
    app.write_text('''#include "os32api.h"
int main(int argc, char **argv, KernelAPI *api)
{
    unsigned start, now, high;
    api->sys_time_now(&start, &high);
    do {
        api->sys_yield();
        api->sys_time_now(&now, &high);
    } while (now - start < 10000000u);
    return 0;
}
''')
    src = PM / "link_log.c"
    code = '#include "exec.h"\n#include "kprintf.h"\n' + src.read_text()
    site = "    if (!pending) {"
    code = edit(code, site, '''    static int previous;
    int depth = exec_nest_level;
    if (depth && depth != previous) {
        kprintf(7, "B04 foreground %d\\n", depth);
        previous = depth;
    }
''' + site)
    meter = directory / "log.c"
    meter.write_text(code)
    make(*PPC_MAKE, f"IMAGE={config}", f"KB_MUT_SRC={src}", f"KB_MUT_FILE={meter}",
         "PPC_INST_MUT_SRC=userland/system/cdinst.c", f"PPC_INST_MUT_FILE={app}", "all", "iso")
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
            records = []

            def capture(kind, *args):
                if kind == "LOG":
                    records.append(args[0])

            op.agent.log = capture
            op.enabled = True
            boot = None
            for attempt in range(2):
                if attempt:
                    vm.deadline = time.monotonic()+150
                    op.submit("reboot", vm.deadline)
                op.wait(lambda: op.operator.ready and op.operator.ready["mode"] == "cui"
                        and op.operator.ready["boot"] != boot, vm.deadline, "missing new shell READY")
                boot = op.operator.ready["boot"]

                def seen(depth):
                    stream = b"".join(r["text"] for r in records if r["boot"] == boot)
                    return f"B04 foreground {depth}".encode() in stream.splitlines()

                op.wait(lambda: seen(1), time.monotonic()+30, "missing shell LOG")
                def command(line, payload):
                    rid, gen = op.submit(line, vm.deadline)
                    result = op.expect_once(rid, gen, payload, vm.deadline)
                    if result["state"] != "done" or result["drop"]:
                        raise Failure("incomplete " + line)

                # This image substitutes the yielding fixture at the cdinst path.
                rid, gen = op.submit("/sbin/cdinst.bin", vm.deadline)
                op.wait(lambda: seen(2) and vm.word("exec_nest_level", 0, vm.deadline) == 2,
                        time.monotonic()+30, "missing app LOG")
                op.expect_once(rid, gen, None, vm.deadline)
                name = f"write/pass{attempt}"
                command(f"echo {boot} > /host/{name}", b"")
                payload = boot.encode() + b"\n"
                if (root / name).read_bytes() != payload:
                    raise Failure("saved bytes mismatch")
                if attempt:
                    previous = op.agent.host_generation
                    op.restart()
                    op.agent.allow_write = ("write",)
                    op.wait(lambda: op.agent.host_generation != previous and op.operator.ready
                            and op.operator.ready["boot"] == boot, vm.deadline, "peer restart")
                command(f"cat /host/{name}", payload)
                print("boot", boot, "LOG and /host readback", flush=True)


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
