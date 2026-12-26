"""Run imgview through the streaming transport with a stub KernelAPI."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "cli"
        subprocess.run(["gcc", message_include(tmp, external=True), "-Itests/support/fixtures/i18n", "-std=gnu11", "-D__cdecl=", "-I.", "-Isdk/include/os32",
                        "-Iuserland/lib/host", "tests/support/fixtures/imgview_result/cli.c",
                        "userland/lib/host/host_call.c", "userland/lib/host/host_conv.c",
                        "-o", exe], check=True)

        def check(colors, status, code, message):
            proc = subprocess.run([exe, str(colors), str(status), "/file/a b.png"],
                                  capture_output=True, text=True, timeout=5)
            expected = f"os32.conv.image CONVERT idx8 5 17 {colors or 256} /file/a b.png"
            if proc.stderr != ("" if status in (-1, -4) else expected):
                raise Failure(f"request or drawing: {proc.stderr!r}")
            if (proc.returncode, proc.stdout) != (code, f"imgview: {message}\n"):
                raise Failure(f"rc={status}: {proc.returncode} {proc.stdout!r}")

        for colors in (16, 256, 0):
            check(colors, 200, 0, "cancelled")
        check(16, 404, 1, "source not found")
        check(256, 422, 1, "not an image")
        check(16, 0, 2, "host link down")
        check(256, -1, 1, "display error")
        check(16, -2, 1, "display error")
        check(16, -3, 2, "host error")
        check(0, -4, 1, "display error")


if __name__ == "__main__":
    main(lambda config: None, verify)
