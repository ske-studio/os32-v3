"""期待の出所: LAN_BULK_DESIGN §2・§3、追記 2026-12-19。"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tests.system.lan_bulk_wire import vector_table


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "rx"
        (exe.parent / "lan_bulk_vectors.inc").write_text(vector_table())
        subprocess.run(["cc", "-ffreestanding", "-O2", "-I.", "-Isys/include", "-Isys/kern",
                        "-I", tmp, "tests/support/fixtures/lan_bulk_rx_host.c",
                        "-o", exe], check=True)
        result = subprocess.run([exe])
        if result.returncode:
            raise Failure(f"bulk receiver mismatch (fixture line {result.returncode})")


if __name__ == "__main__":
    main(lambda config: None, verify)
