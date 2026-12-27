"""Check scanout lifetime across asynchronous flip retirement."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_scan_release", ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
                                     "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/display.c",
                                      "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/modeset.c", "sys/hal/gfx/v2/surface.c"],
               {1: "active scan reference", 2: "retired backing",
                3: "failed restore backing", 4: "restored backing",
                5: "pre-write rejection", 6: "uncertain flip references",
                7: "flip before mode set", 8: "initial mode set",
                9: "mode set supersedes pending flip", 10: "sibling scan"}, gc_sections=True)
