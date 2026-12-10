"""Compare the production GF table and the qualified test classes through HAL and GF."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import UNITS
from tests.support.gfx2_host import main, run_host


def verify(config):
    for registered in (0, 1):
        units = list(UNITS)
        if registered:
            units[units.index("sys/dev/video/geforce/gf_v2_tables.c")] = (
                "tests/support/fixtures/gfx2/gf_v2_test_tables.c")
        run_host("gfx2_gf_preflight", units, {1: "GF preflight"}, gc_sections=True,
                 cflags=[f"-DREGISTERED={registered}", "-DRECOVERY=0", "-DCASE=2",
                         "-DOF_FIXTURE=0", "-D__cdecl=", "-DOS32_GEFORCE_MODULE",
                         "-Wl,-e,preflight_start,--wrap=gf2_emit,--wrap=gf2_kick,--wrap=gf2_fence_poll",
                         "-Wl,--wrap=gf3_fill_emit,--wrap=gf3_copy_emit",
                         "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner",
                         "-fdata-sections", "-Itests/support/fixtures/input_policy"])


if __name__ == "__main__":
    main(lambda config: None, verify)
