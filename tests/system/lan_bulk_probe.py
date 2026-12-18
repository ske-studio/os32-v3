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
        subprocess.run(["cc", "-m32", "-O2", "-DLANBENCH_MEASURE",
                        "-I.", "-Isys/include", "-Isys/kern", "-Isys/hal/time",
                        "-Isdk/include/os32", "-x", "c",
                        "tests/support/fixtures/lan_bulk_bench/probe.inc",
                        "-o", exe], check=True)
        if subprocess.run(["qemu-i386", exe]).returncode:
            raise Failure("IRQ timeline or frozen READ mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
