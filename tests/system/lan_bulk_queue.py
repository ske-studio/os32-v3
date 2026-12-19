"""期待の出所: LAN_BULK_DESIGN 追記 (2026-12-19) H1・N2、確定の E0b の欠けの補い"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

FIX = Path("tests/support/fixtures")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "queue"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-ffreestanding", "-ffunction-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-I" + str(FIX / "sfs_stale_peer"), *include_flags(ROOT),
                        "sys/net/nic_rx.c", FIX / "lan_bulk_queue_host.c",
                        "-o", exe], check=True)
        if subprocess.run([exe]).returncode:
            raise Failure("bulk queue mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
