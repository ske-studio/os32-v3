"""D4 USER blit paths, pixels and failure ordering."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_video_blit", (*BACKING_SOURCES, "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/video_plan.c", "sys/hal/gfx/v2/extended.c",
                             "sys/hal/gfx/v2/video_ext.c", "sys/hal/gfx/v2/video_upload.c",
                             "sys/hal/gfx/v2/video_blit.c", "sys/hal/gfx/v2/video_sample.c",
                             "sys/hal/gfx/v2/video_caps.c", "sys/hal/gfx/v2/video_snapshot.c"),
        {1: "blit setup", 2: "corrected pixels", 3: "scan reference", 4: "empty clip",
         5: "screen owner", 6: "grant", 7: "indexed bands", 8: "continued rows",
         9: "dirty bands", 10: "rows failure", 11: "fence state", 12: "failed wait",
         13: "mapped path", 14: "mapped pixels", 15: "draw wait"},
        gc_sections=True, cflags=(
            "-Wl,--wrap=caller_access_get_user", "-Wl,--wrap=video_begin",
            "-Wl,--wrap=video_bytes", "-Wl,--wrap=gfx_screen_owner",
            "-Wl,--wrap=appslot_gui_present_ok", "-Wl,--wrap=gfx2_session_info",
        ),
    )
