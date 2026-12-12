"""D4 frame resolution and upload planning on product surfaces."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_video_order", (*BACKING_SOURCES, "sys/hal/gfx/v2/video_plan.c"),
        {10: "plane setup", 11: "frame resolution", 12: "plane generation",
         13: "plane owner", 14: "plane state", 15: "alias or duplicate",
         16: "scan reference", 17: "map overlap", 18: "CPU path",
         19: "input extent", 20: "row probes", 21: "upload grammar",
         22: "planner side effects"},
        gc_sections=True, cflags=("-Wl,--wrap=pgalloc_alloc_n_owner",),
    )
