"""PowerMac INDEX8 段 A (DESIGN.final2 §2-2, DESIGN.final §2)."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "window"
        pm = Path("sys/platform/powermac")
        subprocess.run(["gcc", "-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding",
                        "-nostdlib", "-static", "-fno-pie", "-no-pie", "-fno-stack-protector", "-D__cdecl=",
                        "-I.", "-Isys/arch/ppc", f"-I{pm}", *include_flags(ROOT),
                        "tests/support/fixtures/ppc_dac/window.c",
                        pm / "dac_window.c", pm / "hwb_resource.c", "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"DAC window failed at line {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
