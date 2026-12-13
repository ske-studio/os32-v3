"""Exercise guiprob with a scripted WM and foreground input."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main


def verify(config):
    cross = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc"))
    fixtures = ROOT / "tests/support/fixtures"
    with tempfile.TemporaryDirectory() as directory:
        probe = Path(directory) / "probe"
        subprocess.run([cross / "bin/powerpc-elf-gcc", "-mcpu=750", "-msdata=none",
                        "-D__PPC__", "-D__cdecl=", "-std=gnu11", "-ffreestanding",
                        "-ffunction-sections", "-nostdlib", "-Wl,--gc-sections,-e,_start",
                        "-I.", "-Isdk/include", "-Isdk/include/os32",
                        fixtures / "input_policy/entry.S", fixtures / "gfx2/guiprob.c",
                        "-o", probe], check=True)
        result = subprocess.run(["qemu-ppc", probe], timeout=10)
        if result.returncode:
            raise Failure(f"guiprob failed rc={result.returncode}")


if __name__ == "__main__":
    main(lambda config: None, verify)
