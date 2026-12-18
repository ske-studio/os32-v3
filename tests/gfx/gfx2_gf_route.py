"""GeForce module display entry, DRAW, and return to the PC-98 console."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import GF
from tests.gfx.gfx2_pc98_bind import FLAGS, SOURCES
from tests.gfx.gfx2_video_order import check_boot
from tests.support.gfx2_host import main, run_cases, settle

UNITS = [*SOURCES, "sys/platform/pc98/video/pc98_route.c",
         "sys/kern/exec/lease.c", "sys/kern/exec/surface_query.c",
         "sys/dev/video/geforce/gf_present.c",
         *(f"sys/dev/video/geforce/{name}.c" for name in GF)]

def verify(config):
    check_boot("-DGF_BOOT_TEST", "-DGF_PRODUCTION_MODULE")
    flags = [*FLAGS, "-DGF_ROUTE_TEST", "-DOS32_GEFORCE_MODULE", "-Wl,--wrap=gf_draw_release,--wrap=gf_draw_rows"]
    cases = [(UNITS, flags, [f"-DROUTE_CASE={case}"]) for case in range(6)]
    cases.extend((UNITS, flags, ["-DROUTE_CASE=4", f"-DREAD_FAULT={rc}"])
                 for rc in ("OS32_ERR_IO", "OS32_ERR_NOSYS"))
    for result in run_cases("gfx2_gf_route", cases, gc_sections=True):
        settle(result, {
            1: "GF enter", 2: "GF DRAW", 3: "unexpected hardware",
            4: "GF initial palette", 5: "GF raw present", 6: "GF LUT cache",
            7: "GF leave", 8: "GF route order", 9: "GF DIRECT", 10: "GF legacy palette heads",
            11: "GF DIRECT fronts", 12: "GF DIRECT hardware", 13: "GF DIRECT retry",
            14: "GF leave VRAM",
        })


if __name__ == "__main__":
    main(lambda config: None, verify)
