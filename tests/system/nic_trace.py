"""Run the PC-98 probe trace against an initially empty VFS."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

SOURCES = ["tests/support/fixtures/nic_trace.c", "sys/platform/pc98/kdebug/nic_trace.c",
           "sys/kern/kstring_c.c"]


def verify(config):
    cc = Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "trace"
        subprocess.run([cc, "-nostdlib", "-static", "-std=gnu11", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-O2", "-D__cdecl=", "-I.", *include_flags(ROOT),
                        *SOURCES, "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"NIC trace mismatch at observation {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
