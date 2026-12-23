"""LAN_BULK_DESIGN §6 H2 and the resident IRQ contract. Exercise the 82557 and its resident IRQ registration with a latched SCB."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags

FIXTURES = ROOT / "tests/support/fixtures"


def build(config):
    subprocess.run(["make", "build/out/e82557/e82557_imports.h"], check=True)


def verify(config):
    cross = Path(os.environ["CROSS_DIR"]) / "bin"
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "irq"
        flags = ["-DE82557_LIFETIME_TEST", "-nostdlib", "-static", "-std=gnu11", "-ffreestanding", "-fno-pie",
                 "-ffunction-sections", "-fdata-sections", "-O2", "-D__cdecl=",
                 "-I" + str(FIXTURES / "sfs_stale_peer"), "-I.", "-Ibuild/out/e82557",
                 *include_flags(ROOT)]
        facade = Path(tmp) / "facade.o"
        subprocess.run([cross / "i386-elf-gcc", *flags, "-c",
                        FIXTURES / "sfs_stale_peer/facade.c", "-o", facade], check=True)
        names = subprocess.check_output([cross / "i386-elf-nm", "--defined-only", "-g", facade],
                                        text=True).splitlines()
        aliases = [line.split()[-1] for line in names if line.split()[-1] in {
            "e82557_send", "e82557_get_mac", "e82557_state", "e82557_stat"}]
        subprocess.run([cross / "i386-elf-objcopy",
                        "--redefine-sym=dma_alloc=pool_dma_alloc",
                        "--redefine-sym=dma_free=pool_dma_free",
                        *(f"--redefine-sym={name}=facade_{name}" for name in aliases), facade],
                       check=True)
        subprocess.run([cross / "i386-elf-gcc", *flags, "-Wl,--gc-sections", "-Wl,--wrap=net_rx_schedule", facade,
                        FIXTURES / "e82557_irq/model.c", "sys/dev/net/e82557/e82557_eeprom.c",
                        "sys/dev/pci/pci_decode.c", "sys/kern/mm/dma_pool_math.c", "lib/dma_contract.c",
                        "sys/net/nic.c", "sys/kern/machcfg.c", "sys/net/nic_rx.c", "sys/net/rx_work.c",
                        "sys/kern/io_kapi.c", "sys/kern/io_work.c", "sys/kern/io_policy.c",
                        "sys/kern/idle_work.c", "sys/kern/kstring_c.c", "-lgcc", "-o", binary], check=True)
        rc = subprocess.run(["qemu-i386", binary]).returncode
        if rc:
            raise Failure(f"82557 IRQ contract at step {rc}")


if __name__ == "__main__":
    main(build, verify)
