# 期待の出所: POLICY_DEV §10。PC-98 のシェル起動と同じ console 切替。
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "shell"
        for flags in ([], ["-DOS32_C_GUI"]):
            subprocess.run(["gcc", "-std=gnu11", "-D__cdecl=", *flags, "-I.",
                            "-Isys/include", "-Isdk/include/os32", "-Isys/platform/powermac",
                            "-Isys/kern/exec", "sys/platform/powermac/shell_loop_ops.c",
                            "sys/kern/init/gui_fallback.c", "tests/support/gfx_powermac_shell.c", "-o", exe], check=True)
            status = subprocess.run([exe], timeout=5).returncode
            if status:
                raise Failure(f"PowerMac console switch {status}")


if __name__ == "__main__":
    main(lambda config: None, verify)
