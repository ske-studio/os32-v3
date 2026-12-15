"""Verify the gf detach contract against the product implementation."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host
from tests.support.media import make


def verify(config):
    run_host("gfx2_gf_detach", [
        "sys/hal/gfx/v2/backend_reg.c",
        "sys/hal/gfx/v2/draw_bind.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/layer_present.c", "sys/hal/gfx/v2/format.c", "sys/hal/gfx/v2/cursor_blend.c",
        "sys/hal/gfx/v2/draw_dirty.c",
        "sys/hal/gfx/v2/surface.c",
        "sys/hal/gfx/v2/fence.c",
        "sys/hal/gfx/v2/owner_release.c",
        "sys/hal/gfx/v2/vram_heap.c",
        "sys/kern/kstring_c.c",
    ], {1: "gf detach", 2: "gf detach VRAM"}, gc_sections=True,
               cflags=['-fdata-sections', '-Ibuild/out/geforce', '-Isys/platform/pc98/video/geforce'])


if __name__ == "__main__":
    main(lambda config: make("build/out/geforce/geforce_imports.h"), verify)
