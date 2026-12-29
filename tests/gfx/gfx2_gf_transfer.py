"""Verify D2/D3 GF band transfers and the head-specific front below bind."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_cases, settle

PARTS = ("gf_draw_bind gf_draw_transfer gf_v2_preflight gf_v2_tables backend_geforce gf_v2_life gf_v2_fence gf_v2_gart "
         "accel_surface accel_transfer accel_copy accel_scale accel_m2mf accel_ifc "
         "accel_fill accel_mono accel_rop accel_rop3 vram_view").split()
UNITS = [*(f"sys/dev/video/geforce/{name}.c" for name in PARTS), "sys/kern/kstring_c.c"]

def verify(config):
    flags = ["-DOS32_GEFORCE_MODULE", "-fdata-sections"]
    cases = [(UNITS, flags, [f"-DMISFIT={case}"]) for case in range(2)]
    for result in run_cases("gfx2_gf_transfer", cases, gc_sections=True):
        settle(result, {1: "GF DMA model", 2: "GF band bytes and fences",
                        3: "GF bounds before issue", 4: "GF front pixels", 5: "GF misfit front"})

if __name__ == "__main__":
    main(lambda config: None, verify)
