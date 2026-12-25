"""D5 §5. Retained video through the extended dispatcher."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_draw_backing import UNITS
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_overlay", [*UNITS, "sys/hal/gfx/v2/reserved_caps.c"], {1: "overlay contract"}, gc_sections=True,
               cflags=("-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc",
                       "-Wl,--wrap=video_plan_input", "-Wl,--wrap=check_caller_read_range", "-D__cdecl=", "-fdata-sections",
                       "-Itests/support/fixtures/input_policy"))
