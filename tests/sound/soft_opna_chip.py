"""Exercise the production chip registry and virtual OPNA adapter together."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "chip"
        subprocess.run(["gcc", "-m32", "-nostdlib", "-static", "-fno-pie", "-no-pie",
                        "-ffreestanding", "-fno-stack-protector", "-Os", "-D__cdecl=", "-I.",
                        *include_flags(ROOT), "tests/support/fixtures/fm_probe/soft_chip.c",
                        "sys/hal/sound/snd2_chip.c", "sys/dev/sound/soft_opna/soft_opna_chip.c",
                        "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
