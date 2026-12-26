"""Run imgconv through the streaming transport with a stub KernelAPI."""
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
                        "-Iuserland/lib/host", "tests/support/fixtures/imgconv_result/cli.c",
                        "userland/lib/host/host_call.c", "userland/lib/host/host_conv.c",
                        "-o", exe], check=True)

        def check(rc, code, message, expected=None):
            path = Path(tmp) / f"{rc}.osri"
            proc = subprocess.run([exe, str(rc), "/file/a b.png", path],
                                  capture_output=True, text=True)
            if proc.stderr != "os32.conv.image CONVERT osri /file/a b.png":
                raise Failure(f"request line {proc.stderr!r}")
            if expected is None and path.exists():
                raise Failure(f"file on {rc}")
            if expected is not None and (not path.exists() or path.read_bytes() != expected):
                raise Failure(f"saved bytes rc={rc}")
            if (proc.returncode, proc.stdout) != (code, f"imgconv: {message.format(path)}\n"):
                raise Failure(f"rc={rc}: {proc.returncode} {proc.stdout!r}")

        check(200, 0, "saved {} (5 bytes)", b"OS\x00\xffI")
        check(404, 1, "source not found")
        check(422, 1, "not an image")
        check(0, 2, "host link down")
        check(-1, 4, "cannot create {}")
        check(-2, 4, "write error", b"")


if __name__ == "__main__":
    main(lambda config: None, verify)
