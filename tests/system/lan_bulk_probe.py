"""期待の出所: LAN_BULK_DESIGN 追記 2026-12-19 §7 M0・N5。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "probe"
        # Same freestanding i386 build as tests/support/gfx2_host.py: no 32-bit libc needed.
        subprocess.run(["gcc", "-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding",
                        "-fno-pie", "-no-pie", "-fno-stack-protector", "-nostdlib", "-static",
                        "-DLANBENCH_MEASURE",
                        "-I.", "-Isys/include", "-Isys/kern", "-Isys/hal/time",
                        "-Isdk/include/os32", "-x", "c",
                        "tests/support/fixtures/lan_bulk_bench/probe.inc", "-lgcc",
                        "-o", exe], cwd=ROOT, check=True)
        if subprocess.run(["qemu-i386", exe]).returncode:
            raise Failure("IRQ timeline or frozen READ mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
