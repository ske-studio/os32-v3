from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "wm_ime_guard",
        ["sys/kern/exec/exec.c", "sys/kern/exec/ring3_str.c", "sys/kern/gui.c"],
        cflags=("-fdata-sections", "-D__KERNEL_BUILD__"),
    )
