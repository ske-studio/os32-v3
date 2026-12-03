from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "kbd_inject_fifo",
        ["sys/kern/kbd_inject.c"],
        cflags=("-DKBD_INJECT_NO_IRQ_LOCK",),
    )
