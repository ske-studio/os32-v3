"""Run each loader scenario in a fresh process."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "core"
        subprocess.run(["cc", "-std=gnu11", "-D__cdecl=", "-Isdk/include/os32",
                        "-Isdk/include", "-Iuserland/lib/msg", "userland/lib/msg/os32_msg.c",
                        "userland/lib/msg/os32_msg_printf.c", "tests/support/fixtures/i18n/core.c", "-o", exe], check=True)
        for case in ("yes", "english", "none", "alloc", "open", "prepare", "bind", "step", "capacity"):
            result = subprocess.run([exe, case], stdout=subprocess.PIPE)
            if result.returncode or result.stdout != (b"002a% abc" if case == "yes" else b""):
                raise Failure(f"message lookup failed for {case}")


if __name__ == "__main__":
    main(lambda config: None, verify)
