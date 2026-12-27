"""Exercise the public video allocation API with real HAL providers."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx import gfx2_of_session, gfx2_pixel_ops
from tests.support.gfx2_host import main, run_host


def verify(config):
    units = ["userland/lib/gfx/v2/video_frame.c"]
    if config == "pc98":
        units.extend([*gfx2_pixel_ops.SOURCES, "sys/hal/gfx/v2/caps.c",
                      "tests/support/fixtures/gfx2/gfx2_pixel_gf_caps.c",
                      "sys/dev/video/geforce/gf_v2_tables.c"])
        flags = ["-fdata-sections"]
    else:
        units.extend(gfx2_of_session.SOURCES[1:])
        flags = [*gfx2_of_session.FLAGS, "-DGFX2_VIDEO_ALLOC_OF"]
    run_host("gfx2_video_alloc", units, {1: "video allocation"}, gc_sections=True, cflags=flags)


if __name__ == "__main__":
    main(lambda config: None, verify)
