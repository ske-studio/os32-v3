"""Observe raw pixels and transfer padding through public submit."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check

if __name__ == "__main__":
    host_check("gfx2_pixel_ops", [*BACKING_SOURCES, "sys/hal/gfx/v2/palette_state.c",
                                   "sys/hal/gfx/palette.c", "sys/hal/gfx/v2/session.c",
                                   "sys/hal/gfx/v2/enum.c"],
               {2: "ROP3 truth table", 3: "pattern phase", 4: "raw keys and pitch",
                5: "converted source and ROP4 mask", 6: "indexed destination tie"},
               gc_sections=True)
