"""Check saturated flip budgets and the remaining wait across wrap."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_deadline",
        [
            "sys/hal/gfx/v2/layer_head.c", "sys/hal/gfx/v2/display.c",
            "sys/dev/video/geforce/display/flip.c",
            "sys/dev/video/geforce/gf_v2_display.c",
            "sys/dev/video/geforce/gf_v2_life.c",
        ],
        {
            1: "long flip budget",
            2: "original deadline across wrap",
            3: "bound flip issued",
        },
        gc_sections=True,
        cflags=("-Wl,-e,deadline_start", "-Wl,--wrap=gf4_flip"),
    )
