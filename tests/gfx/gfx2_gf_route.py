"""GeForce module display entry, DRAW, and return to the PC-98 console."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import GF
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.support.gfx2_host import main, run_host

UNITS = [*SOURCES, "sys/platform/pc98/video/pc98_route.c",
         "sys/kern/exec/lease.c", "sys/kern/exec/surface_query.c",
         "sys/dev/video/geforce/gf_present.c",
         *(f"sys/dev/video/geforce/{name}.c" for name in GF)]

def verify(config):
    for case in range(5):
        run_host("gfx2_gf_route", UNITS, {1: "GF enter", 2: "GF DRAW", 3: "unexpected hardware",
                 4: "GF initial palette", 5: "GF raw present", 6: "GF LUT cache",
                 7: "GF leave", 8: "GF route order", 9: "GF DIRECT", 10: "GF legacy palette heads"},
                 gc_sections=True, cflags=[*FLAGS, "-DGF_ROUTE_TEST", "-DOS32_GEFORCE_MODULE",
                    f"-DROUTE_CASE={case}", "-Wl,--wrap=gf_draw_release"])

if __name__ == "__main__":
    main(lambda config: None, verify)
