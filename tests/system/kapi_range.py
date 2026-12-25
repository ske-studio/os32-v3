"""Check fixed argument copies and sys_time_now output permissions."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check(
        "kapi_range",
        ["sys/arch/x86/kernel/kapi_call.c", "sys/kern/exec/access_walk.c",
         "sys/kern/exec/redir_access.c", "sys/kern/exec/exec.c",
         "sys/kern/exec/ring3_str.c", "sys/kapi/kapi_sysinfo.c",
         "sys/kapi/kapi_strings.c", "sys/hal/block/dev.c"],
        kstring=True,
        cflags=("-fdata-sections", "-D__KERNEL_BUILD__", "-include",
                "tests/support/fixtures/kselftest/kapi_range_irq.h",
                "-Wl,--wrap=ring3_fault_kill,--section-start=.user_pages=0x80000000"),
    )
