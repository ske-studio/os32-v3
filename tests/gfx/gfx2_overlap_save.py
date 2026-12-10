"""Observe overlap planning, allocation and execution through public submit."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check

if __name__ == "__main__":
    host_check("gfx2_overlap_save", [*BACKING_SOURCES, "sys/hal/gfx/v2/palette_state.c",
                                   "sys/hal/gfx/palette.c", "sys/hal/gfx/v2/session.c",
                                   "sys/hal/gfx/v2/enum.c"],
               {2: "backing row direction", 3: "scratch failure before issue",
                4: "snapshot after preceding fill", 5: "wide horizontal overlap",
                6: "overlapping mask after preceding fill"},
               gc_sections=True)
