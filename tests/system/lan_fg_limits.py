"""Exercise real link retry timers and NIC foreground receive limits."""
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
        exe = Path(tmp) / "lan-fg-limits"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-Itests/support/fixtures/sfs_stale_peer",
                        "-Isys/platform/powermac", *include_flags(ROOT),
                        "tests/support/fixtures/lan_fg_limits.c", "sys/net/nic.c",
                        "sys/net/nic_rx.c", "sys/net/rx_work.c", "sys/net/link_notify.c",
                        "sys/net/bulk_rx.c", "sys/net/bulk_tx.c", "sys/kern/kstring_c.c",
                        "-o", exe], check=True)
        if rc := subprocess.run([exe]).returncode:
            raise Failure(f"LAN foreground limit mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
