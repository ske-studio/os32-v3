"""Observe GF flip submission and retirement through the display backend."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_gf_flip", ["sys/hal/gfx/v2/display.c", "sys/hal/gfx/v2/layer_head.c",
                                "tests/support/fixtures/gfx2/layer_unused.c",
                                "sys/dev/video/geforce/display/flip.c",
                                "sys/dev/video/geforce/gf_v2_display.c",
                                "sys/dev/video/geforce/gf_v2_life.c"],
               {1: "pre-write rejection", 2: "post-write uncertainty",
                3: "pending readback", 4: "confirmed retirement",
                5: "vblank retirement", 6: "flip before mode set", 7: "disabled scan",
                8: "bound public flip"}, gc_sections=True)
