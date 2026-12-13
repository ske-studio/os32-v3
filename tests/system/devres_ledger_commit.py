from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.kselftest_host import host_check

if __name__ == "__main__":
    host_check("devres_ledger_commit", ["sys/kern/mm/physmem.c"],
               cflags=["-fsanitize=shift-exponent", "-Wl,--defsym=__kernel_resident_end=0x375000",
                       "-Wl,--defsym=__ledger_fixed_start=0x17d000",
                       "-Wl,--defsym=__ledger_fixed_end=0x180000"])
