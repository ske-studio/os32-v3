"""Check RAM requests against the peek contract with synthetic page attributes."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

SOURCES = ["tests/support/fixtures/kpeek/ram.c", "sys/kern/kdebug/kpeek.c",
           "tests/support/fixtures/input_policy/entry.S"]


def verify(config):
    cc = Path(os.environ.get("CROSS_DIR", Path.home() / "opt/cross")) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "peek"
        subprocess.run([cc, "-nostdlib", "-static", "-std=gnu11", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-O2", "-D__cdecl=", "-I.", "-Itests/support/fixtures/kpeek", *include_flags(ROOT),
                        *SOURCES, "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"peek fixture exit {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
