"""Run the USER and resident kernel entry probes for the selected CPU."""
import os
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_draw_abi import verify_slots
from tests.support.media import main
from tests.support.product import build


def verify(config):
    ppc = config == "powermac"
    if ppc:
        cc = Path(os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")) / "bin/powerpc-elf-gcc"
        flags = ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi", "-msdata=none", "-D__PPC__"]
    else:
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        flags = ["-march=i386"]
    with tempfile.TemporaryDirectory() as directory:
        verify_slots(config, cc, flags, Path(directory))


if __name__ == "__main__":
    main(build, verify)
