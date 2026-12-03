from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "kernel_print",
        [
            "sys/kern/kprintf.c",
            "sys/kern/kprintf_attr.c",
            "sys/platform/pc98/console_attr.c",
        ],
    )
