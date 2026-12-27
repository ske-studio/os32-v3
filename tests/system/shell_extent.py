"""Exercise resident placement against the physical page ledger."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("shell_extent", ["sys/kern/mm/physmem.c", "sys/kern/exec/shell_extent.c"],
               {}, gc_sections=True, cflags=[
                   "-Wl,--defsym=__kernel_resident_end=0x375000",
                   "-Wl,--defsym=__ledger_fixed_start=0x17d000",
                   "-Wl,--defsym=__ledger_fixed_end=0x180000",
                   "-Wl,--section-start=.stacks=0x4f6000,-u,stacks"])
