"""Exercise the resident heap against a finite physical page pool."""
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def verify(config):
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    exe = Path(os.environ["OS32_VERIFY_OUT"]) / "exec-heap"
    includes = ("sys/include", "sys/arch/x86", "sys/platform/pc98", "sys/kern",
                "sys/kern/mm", "sys/kern/exec", "sdk/include/os32", "lib")
    subprocess.run([cc, "-O2", "-ffreestanding", "-ffunction-sections", "-fdata-sections",
                    "-D__cdecl=", "-nostdlib", *["-I" + path for path in includes],
                    "tests/support/fixtures/exec_heap.c", "tests/support/fixtures/input_policy/entry.S",
                    "sys/kern/exec/exec_heap.c", "sys/kern/mm/kmalloc.c", "sys/kern/kstring.c",
                    "sys/kern/kstring_c.c", "-Wl,--gc-sections", "-lc", "-lgcc", "-o", exe], check=True)
    subprocess.run(["qemu-i386", exe], check=True, timeout=30)


if __name__ == "__main__":
    main(lambda config: None, verify)
