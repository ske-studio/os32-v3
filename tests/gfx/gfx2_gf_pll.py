"""Verify the gf pll contract against the product implementation."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_gf_pll", [
        "sys/dev/video/geforce/display/modeset.c",
        "sys/dev/video/geforce/display/transaction.c",
        "sys/dev/video/geforce/display/save.c",
        "sys/dev/video/geforce/display/tmds.c",
        "sys/dev/video/geforce/gf_v2_display.c",
        "sys/dev/video/geforce/gf_v2_life.c",
        "sys/hal/gfx/v2/modeset.c",
    ], {1: "gf pll"}, gc_sections=True,
               cflags=['-fdata-sections', '-DGF_PRODUCTION_MODULE', '-D__cdecl='])
