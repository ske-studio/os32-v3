"""Check partial PCM supply and STOP using the foreground OPNA fixture."""
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


FIXTURE = Path("tests/support/fixtures/irq12_delivery/supply.c")


def verify(config):
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "supply"
    subprocess.run(["gcc", "-m32", "-nostdlib", "-static", "-fno-pie", "-no-pie",
                    "-ffreestanding", "-O2", "-D__cdecl=", "-Itests/support/fixtures/fm_control",
                    *include_flags(ROOT), FIXTURE,
                    "sys/dev/sound/soft_opna/soft_opna_run.c", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
