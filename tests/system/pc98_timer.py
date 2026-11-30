"""Drive the PC-98 foreground provider, public clock and PIC with a port model."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    fixture = Path("tests/support/fixtures/pc98_timer")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "timer"
        irq7 = Path(tmp) / "irq7.asm"
        irq7_obj = Path(tmp) / "irq7.o"
        stubs = Path("sys/arch/x86/kernel/isr_stub.asm").read_text()
        # Keep the real and spurious branches, replacing only privileged operations.
        start = stubs.index("global irq_stub_7\n")
        end = stubs.index("\n;; ===", stubs.index(".real:", start))
        irq7.write_text((fixture / "irq7.inc").read_text() + stubs[start:end])
        subprocess.run(["nasm", "-felf32", irq7, "-o", irq7_obj], check=True)
        subprocess.run(["gcc", "-m32", "-nostdlib", "-static", "-no-pie", "-fno-pie",
                        "-ffreestanding", "-fno-stack-protector", "-O2", "-ffunction-sections",
                        "-fdata-sections", "-Wl,--gc-sections", "-D__cdecl=", "-I" + str(fixture),
                        "-I.", *include_flags(Path.cwd()), fixture / "model.c", irq7_obj,
                        "sys/platform/pc98/tsc_math.c", "sys/platform/pc98/pit_time.c",
                        "lib/divdi3.c", "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
