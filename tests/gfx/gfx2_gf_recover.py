"""Verify the gf recover contract against the product implementation."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_gf_recover", [
        "sys/dev/video/geforce/gf_v2_display.c",
        "sys/dev/video/geforce/gf_v2_life.c",
        "sys/dev/video/geforce/gf_v2_fence.c",
        "sys/dev/video/geforce/gf_v2_gart.c",
        "sys/dev/video/geforce/instmem.c",
        "sys/hal/gfx/v2/modeset.c",
    ], {1: "gf recover"}, gc_sections=True,
               cflags=['-fdata-sections'])
