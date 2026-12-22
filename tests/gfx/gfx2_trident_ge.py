"""Trident S1–S4: real HAL submission against an INDEX8 BLT and line model."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_trident_draw import OPTIONS, UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    units = [*UNITS, "tests/support/fixtures/gfx2/trident_ge_fake.c"]
    cases = [(units, OPTIONS, ["-DTRI_DIRECT=0", "-DTRI_PARENT_CASE=0", f"-DTRI_GE_TEST={mask}"])
             for mask in (0, 1, 3, 7, 15, 31)]
    for result in run_cases("gfx2_trident_ge", cases, gc_sections=True):
        settle(result, {
            40: "GE pitch", 41: "GE capacity", 42: "GE submission",
            43: "GE route", 44: "GE pixels", 45: "GE stale reads",
            46: "GE present", 47: "GE INDEX8 argument", 48: "GE rows",
            49: "GE mode lifetime", 50: "GE copy", 51: "GE scan",
            52: "GE present transfers", 53: "GE layer base", 54: "GE line",
        })


if __name__ == "__main__":
    main(lambda config: None, verify)
