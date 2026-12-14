"""200行のPRAM各byte・empty・DP・帰線と14箇所の停止再開、入口から100/200msの期限を照合."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_planar_budget", ["sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c", "sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/cursor_blend.c", "sys/hal/gfx/v2/format.c",
                                "sys/hal/gfx/v2/draw_dirty.c", "sys/hal/gfx/v2/session.c",
                               "sys/hal/gfx/v2/fence.c", "sys/platform/pc98/gfx_selector.c"],
        {4: "scroll port order", 5: "fence wait arguments", 6: "stop callbacks",
         7: "present_draw on stopped adapter"}, gc_sections=True, cflags=("-Wl,--wrap=gfx2_bind_draw",))
