"""Probe Trident candidate sync bind, window readback and old CLIENT lease."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_candidate_window",
        ["sys/dev/video/trident/present.c", "sys/hal/gfx/sync/sync_write.c",
         "sys/kern/exec/lease.c"],
        {2: "candidate last row", 3: "old window and CLIENT lease",
         5: "route repeated on mode change"},
        gc_sections=True, cflags=("-fdata-sections", "-include", "tests/support/fixtures/gfx2/host_irq.h"))
