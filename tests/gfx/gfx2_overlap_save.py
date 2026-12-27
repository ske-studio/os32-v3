"""Observe overlap planning, allocation and execution through public submit."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check

if __name__ == "__main__":
    host_check("gfx2_overlap_save", [*BACKING_SOURCES, "tests/support/fixtures/gfx2/layer_unused.c",
                                     "sys/hal/gfx/v2/palette_state.c",
                                   "sys/hal/gfx/palette.c", "sys/hal/gfx/v2/session.c",
                                   "sys/hal/gfx/v2/enum.c"],
               {},
               gc_sections=True)
