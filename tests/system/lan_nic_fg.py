"""LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ)、§5 G1 共有 BH"""
from pathlib import Path
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.system.nic_dispatch import verify as verify_dispatch
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    verify_dispatch(config)
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "ne2k"
        subprocess.run(["cc", "-std=gnu11", "-ffreestanding", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-O2", "-D__cdecl=",
                        "-DLGY_SHARED_FG_TEST", "-Itests/support/fixtures/pcm_route", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/lgy_irq/device.c",
                        "sys/kern/kstring_c.c", "sys/net/rx_work.c", "sys/dev/net/ne2000/ne2000_ring.c",
                        "-o", exe], check=True)
        rc = subprocess.run([exe]).returncode
        if rc:
            raise Failure(f"NE2K shared unit mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
