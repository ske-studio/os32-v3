"""Exercise the DP8390D shared IRQ, packet ring and attach failure paths."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "lgy_irq"
        subprocess.run(["gcc", "-m32", "-nostdlib", "-static", "-std=gnu11",
                        "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                        "-fno-pie", "-no-pie", "-O2", "-D__cdecl=", "-Wl,--gc-sections",
                        "-Itests/support/fixtures/pcm_route", "-I.", *include_flags(ROOT),
                        "tests/support/fixtures/lgy_irq/device.c", "sys/kern/kstring_c.c",
                        "sys/net/rx_work.c", "sys/dev/net/ne2000/ne2000_ring.c", "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe], timeout=30).returncode
        if rc:
            cases = {1: "IRQ refusal", 2: "publication lifetime", 3: "idle TX",
                     4: "shared IRQ", 5: "masked arrival", 6: "coalesced PRX",
                     7: "OVW before ring release", 8: "TX completion", 9: "CURR outside drain",
                     10: "periodic NIC registration", 11: "OVW during drain",
                     12: "RX byte credit"}
            raise Failure("FAIL " + cases.get(rc, str(rc)))


if __name__ == "__main__":
    main(lambda config: None, verify)
