"""Link PMAP fixtures with the PC-98 USB conversion and table objects."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.pad2_map_host import EXAMPLE, GEN
from tests.support.media import Failure, main


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "devices.txt"
        exe = Path(tmp) / "probe"
        for row in (EXAMPLE, ""):
            source.write_text(row + "\n")
            subprocess.run([sys.executable, "-B", GEN, source, Path(tmp) / "padmap.bin"],
                           check=True)
            subprocess.run([cc, "-Os", "-ffreestanding", "-nostdlib", "-static",
                            "-Isys/include", "-Isys/arch/x86", "-Isdk/include/os32",
                            "-Isys/dev/usb", "-Wa,-I" + tmp,
                            *([] if row else ["-DEMPTY_TABLE"]),
                            "sys/dev/usb/pad2_map.c", "sys/dev/usb/pad2_table.S",
                            "tests/support/fixtures/input_policy/entry.S",
                            "tests/support/fixtures/padmap/map.c", "-o", exe], check=True)
            result = subprocess.run(["qemu-i386", exe])
            if result.returncode == 201:
                raise Failure("pad2 inverted +a2 at zero expected 255")
            if result.returncode:
                raise Failure(f"pad2 map assertion {result.returncode} failed")


if __name__ == "__main__":
    main(lambda config: None, verify)
