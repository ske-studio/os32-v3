"""Verify quiesce timeout leaves head unchanged."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check("gfx2_modeset", ["tests/support/fixtures/gfx2/layer_unused.c", "sys/hal/gfx/v2/format.c",
                                "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/modeset.c"],
               {1: "quiesce timeout leaves head unchanged"}, gc_sections=True)
