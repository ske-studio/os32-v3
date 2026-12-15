"""Trident cursor transitions on the production DRAW and mode paths."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_trident_draw import OPTIONS, UNITS
from tests.support.gfx2_host import run_cases, settle, main


def verify(config):
    cases = [(UNITS, OPTIONS, ["-DTRI_DIRECT=0", "-DTRI_PARENT_CASE=0"])]
    settle(run_cases("gfx2_trident_layer", cases, gc_sections=True)[0], {
        30: "Trident cursor prepare and display", 31: "Trident cursor SW",
        32: "Trident cursor DAC", 33: "Trident cursor third",
        34: "Trident cursor hide", 35: "Trident cursor mode",
    })


if __name__ == "__main__":
    main(lambda config: None, verify)
