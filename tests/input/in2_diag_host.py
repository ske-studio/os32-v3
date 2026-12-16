import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make
from tools.mkpkg import read_pkg


def build(config):
    make("packages")


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "diag"
        subprocess.run([cc, "-ffreestanding", "-nostdlib", "-static", "-D__cdecl=",
                        "-Isdk/include", "-Isdk/include/os32", fixture / "entry.S",
                        fixture / "in2_diag.c", "userland/diag/in2_test.c", "-lc", "-o", exe],
                       check=True)
        if subprocess.run(["qemu-i386", exe], timeout=10).returncode:
            raise Failure("in2 diagnostic script")
    copies = [(pkg.name, data) for pkg in Path("packages").glob("*.PKG")
              for path, _, data in read_pkg(pkg)[1] if path == "/usr/bin/in2_test.bin"]
    if copies != [("NORMAL.PKG", Path("userland/diag/in2_test.bin").read_bytes())]:
        raise Failure("in2 diagnostic package")


if __name__ == "__main__":
    main(build, verify)
