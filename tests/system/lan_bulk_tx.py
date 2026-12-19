"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tests.system.lan_bulk_wire import FIX, vector_table


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "sender"
        (exe.parent / "lan_bulk_vectors.inc").write_text(vector_table())
        subprocess.run(["cc", "-std=gnu11", "-O2", "-Wall", "-Werror", "-I.",
                        "-Isys/include", "-I", tmp, FIX / "lan_bulk_tx_host.c",
                        "-o", exe], check=True)
        if subprocess.run([exe]).returncode:
            raise Failure("bulk sender trace mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
