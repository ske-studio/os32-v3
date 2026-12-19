"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
FIX = Path("tests/support/fixtures")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "capacity"
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-Isys/include", FIX / "lan_bulk_capacity_host.c",
                        "-o", exe], check=True)
        if subprocess.run([exe]).returncode:
            raise Failure("bulk capacity mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
