"""Exercise the public cursor calls through a packed DRAW binding."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_draw_backing import UNITS
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_cursor_layer", UNITS + ["sys/hal/gfx/v2/cursor_layer.c",
                                            "sys/hal/gfx/v2/caps.c"],
               {1: "cursor layer"}, gc_sections=True,
               cflags=("-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc",
                       "-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"))
