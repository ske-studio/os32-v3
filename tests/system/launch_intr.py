from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "launch_intr",
        ["sys/kern/kbd_inject.c", "sys/kern/exec/launch.c"],
        kstring=True,
        cflags=("-DKBD_INJECT_NO_IRQ_LOCK",),
    )
