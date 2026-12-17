"""Exercise the production adapters and shared tick/foreground dispatch on a model clock."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

SOURCES = ["tests/support/fixtures/nic_dispatch/dispatch.c", "sys/net/nic.c", "sys/kern/machcfg.c", "sys/kern/kstring_c.c",
           "sys/dev/net/ne2000/nic_lgy98.c", "sys/dev/net/e82557/nic_e82557.c",
           "sys/platform/powermac/nic_gem.c"]


def verify(config):
    cc = Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "dispatch"
        subprocess.run([cc, "-nostdlib", "-static", "-std=gnu11", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-O2", "-D__cdecl=", "-Itests/support/fixtures/sfs_stale_peer",
                        "-Isys/platform/powermac", "-I.", *include_flags(ROOT),
                        *SOURCES, "-o", exe], check=True)
        for args in ([], ["gem"]):
            rc = subprocess.run(["qemu-i386", exe, *args]).returncode
            if rc:
                raise Failure(f"NIC dispatch mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
