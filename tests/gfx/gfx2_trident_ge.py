"""Trident S1–S5, S7: real HAL submission against an INDEX8/RGB565 BLT and line model."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_trident_draw import OPTIONS, UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    units = [*UNITS, "tests/support/fixtures/gfx2/trident_ge_fake.c"]
    flags = [*OPTIONS, "-Itests/support/fixtures/gfx2/ge_include"]
    cases = [(units, flags, ["-DTRI_DIRECT=0", "-DTRI_PARENT_CASE=0",
                             f"-DTRI_GE_TEST={mask}", f"-DTRI_RULE={rule}"])
             for mask in (0, 1, 3, 7, 15, 31, 63, 191, 255)
             for rule in (("GE_NORMAL", "GE_WIDE", "GE_TIE") if mask == 31 else
                          ("GE_NORMAL", "GE_WIDE") if mask == 63 else ("GE_NORMAL",))]
    for result in run_cases("gfx2_trident_ge", cases, gc_sections=True):
        settle(result, {
            40: "GE pitch", 41: "GE capacity", 42: "GE submission",
            43: "GE route", 44: "GE pixels", 45: "GE stale reads",
            46: "GE present", 47: "GE INDEX8 argument", 48: "GE rows",
            49: "GE mode lifetime", 50: "GE copy", 51: "GE scan",
            52: "GE present transfers", 53: "GE layer base", 54: "GE line",
            55: "GE trace", 56: "GE layout", 57: "GE key",
        })


if __name__ == "__main__":
    main(lambda config: None, verify)
