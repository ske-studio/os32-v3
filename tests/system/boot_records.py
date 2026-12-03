from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "boot_records",
        [
            "sys/platform/pc98/bootinfo_check.c",
            "sys/kern/init/bootlog.c",
        ],
        kstring=True,
        cflags=["-DBOOTLOG_NO_IRQ_LOCK"],
    )
