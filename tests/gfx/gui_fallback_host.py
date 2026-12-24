# 期待の出所: PPC_GUI_SHLIB_DESIGN §3 と §1-1 の PC-98 の案内。
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "fallback"
        subprocess.run(["gcc", "-std=gnu11", "-D__cdecl=", "-I.", "-Isys/include",
                        "-Isdk/include/os32", "-Isys/kern/exec", "sys/kern/init/gui_fallback.c",
                        "tests/support/gui_fallback_host.c", "-o", exe], check=True)
        subprocess.run([exe], check=True, timeout=5)


if __name__ == "__main__":
    main(lambda config: None, verify)
