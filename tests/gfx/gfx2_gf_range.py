"""Verify GART reads require a bound range."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_channel import ERRORS, SOURCES
from tests.support.gfx2_host import run_host
from tests.support.media import main


def verify(config):
    run_host("gfx2_gf_geometry", ["sys/dev/video/geforce/accel_surface.c", "sys/dev/video/geforce/accel_fill.c"],
               {1: "GART reads require a bound range", 2: "bound GART source allowed"}, gc_sections=True)
    run_host("gf_v2_ops", SOURCES, {**ERRORS, 1: "GART destination FILL rejected"}, gc_sections=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
