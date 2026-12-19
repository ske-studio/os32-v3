"""LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ)。
Exercise the production adapters and shared tick/foreground dispatch on a model clock."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

SOURCES = ["tests/support/fixtures/nic_dispatch/dispatch.c", "sys/net/nic.c", "sys/net/rx_work.c", "sys/kern/machcfg.c", "sys/kern/kstring_c.c",
           "sys/dev/net/ne2000/nic_lgy98.c", "sys/dev/net/e82557/nic_e82557.c",
           "sys/platform/powermac/nic_gem.c"]


def verify(config):
    native = config == "local"
    compiler = ("cc" if native else
                Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin/i386-elf-gcc")
    flags = ["-DNATIVE_HOST"] if native else ["-nostdlib", "-static"]
    runner = [] if native else ["qemu-i386"]
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "dispatch"
        subprocess.run([compiler, *flags, "-std=gnu11", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-O2", "-D__cdecl=", "-Itests/support/fixtures/sfs_stale_peer",
                        "-Isys/platform/powermac", "-I.", *include_flags(ROOT),
                        *SOURCES, "-o", exe], check=True)
        for args in ([], ["gem"]):
            rc = subprocess.run([*runner, exe, *args]).returncode
            if rc:
                raise Failure(f"NIC dispatch mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
