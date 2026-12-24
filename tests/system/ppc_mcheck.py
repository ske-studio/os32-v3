"""PowerMac PCI と物理の窓。例外フレームと橋の解除をホストで検査。"""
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
        exe = Path(tmp) / "mcheck"
        pm = Path("sys/platform/powermac")
        subprocess.run(["gcc", "-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding",
                        "-nostdlib", "-static", "-fno-pie", "-no-pie", "-fno-stack-protector", "-D__cdecl=",
                        "-I.", "-Isys/arch/ppc", f"-I{pm}", *include_flags(ROOT),
                        "-DPPC_TRAP_HOST_TEST", "-DPPC_CPU_HOST_TEST", "-DPM_PCI_FAKE_LANE",
                        "-DPM_PCI_FAKE_MMIO", "-ffunction-sections", "-Wl,--gc-sections",
                        "tests/support/fixtures/ppc_mcheck.c",
                        pm / "pci_config.c", "sys/arch/ppc/kernel_trap.c", "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc:
            raise Failure(f"PCI machine check exit {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
