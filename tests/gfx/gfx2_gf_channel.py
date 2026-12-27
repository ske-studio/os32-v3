"""Verify custom emit restores default ROP on failure."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


SOURCES = [
    "sys/dev/video/geforce/gf_draw_transfer.c", "sys/dev/video/geforce/gf_v2_preflight.c", "sys/dev/video/geforce/gf_v2_tables.c",
    "sys/dev/video/geforce/accel_copy.c",
    "sys/dev/video/geforce/accel_scale.c",
    "sys/dev/video/geforce/accel_surface.c",
    "tests/support/fixtures/gfx2/gf_v2_weak.c",
    "sys/dev/video/geforce/gf_v2_fence.c",
    "sys/dev/video/geforce/gf_v2_life.c",
    "sys/dev/video/geforce/accel_rop3.c",
    "sys/dev/video/geforce/accel_rop.c",
    "sys/dev/video/geforce/vram_view.c",
    "sys/hal/gfx/v2/check_op.c",
]
ERRORS = {1: "custom emit restores default ROP on failure", 2: "clipped opaque MONO selects SW"}


if __name__ == "__main__":
    host_check("gf_v2_ops", SOURCES, ERRORS, gc_sections=True)
