"""Verify pending failed writes become lost."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_fence", ["sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c"],
               {22: "pending failed writes become lost",
                65: "F1 known failure precedes refresh", 66: "F2 newly observed failure returns IO",
                68: "F4 confirmed completion precedes the failure interval",
                71: "F1 known failure order, F2 new fault IO, F4 confirmed completion",
                72: "wait(2) returned 0 after the second failure",
                80: "two failure intervals preserve failed and completed fences"}, gc_sections=True)
