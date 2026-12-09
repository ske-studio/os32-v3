"""Observe committed INDEX8 pixels and palette remapping on the OF aperture."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

SOURCES = [
    "sys/dev/video/of_fb/backend_of_fb.c",
    "sys/dev/video/of_fb/of_fb_draw.c",
    "sys/dev/video/of_fb/of_fb_v2.c",
    "sys/hal/gfx/v2/enum.c",
    "sys/hal/gfx/v2/caps.c",
    "sys/kern/kstring_c.c",
]

if __name__ == "__main__":
    host_check("gfx2_of_pixels", SOURCES, {1: "OF pixel contract"},
               gc_sections=True, cflags=("-fdata-sections",))
