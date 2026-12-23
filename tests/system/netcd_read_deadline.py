"""Check image identity and stream reuse across a long sequential read."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "read"
        subprocess.run(["gcc", "-std=gnu11", "-ffreestanding", "-D__cdecl=", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/netcd_read_deadline/read.c",
                        "sys/dev/block/netcd.c", "sys/kern/kstring_c.c", "-o", exe],
                       cwd=ROOT, check=True)
        result = subprocess.run([exe])
        if result.returncode:
            raise Failure(f"netcd stream mismatch {result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
