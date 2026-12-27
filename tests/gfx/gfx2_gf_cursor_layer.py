"""Verify the GF cursor contract against the product implementation."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_gf_cursor_layer", [
        "tests/support/fixtures/gfx2/layer_unused.c",
        "sys/dev/video/geforce/layer_cursor.c", "sys/dev/video/geforce/display/cursor.c",
        "sys/dev/video/geforce/display/dpms.c", "sys/kern/kstring_c.c",
        "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c",
        "sys/hal/gfx/v2/cursor_blend.c", "sys/hal/gfx/v2/format.c", "lib/divdi3.c",
        "sys/dev/video/geforce/display/modeset.c",
        "sys/dev/video/geforce/display/transaction.c",
        "sys/dev/video/geforce/display/save.c",
        "sys/dev/video/geforce/display/tmds.c",
        "sys/dev/video/geforce/gf_v2_display.c",
        "sys/dev/video/geforce/gf_v2_life.c",
        "sys/hal/gfx/v2/modeset.c",
        "sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/cursor_layer.c",
    ], {1: "GF cursor"}, gc_sections=True,
               cflags=["-Wl,-e,cursor_start", '-fdata-sections', '-DGF_PRODUCTION_MODULE', '-D__cdecl='])
