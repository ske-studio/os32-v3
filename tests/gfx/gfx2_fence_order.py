"""Verify issued fence advances after emission."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_fence", ["sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c"],
               {33: "issued fence advances after emission"}, gc_sections=True)
