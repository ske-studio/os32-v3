"""Run the user command and DRAW library against the GeForce display model."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
    flags = ["-DRECOVERY=5", "-DCASE=2", "-DOF_FIXTURE=0", "-D__cdecl=",
             "-DOS32_GEFORCE_MODULE", "-Wl,-e,user_start",
             "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner",
             "-fdata-sections", "-Itests/support/fixtures/input_policy",
             "-U_FORTIFY_SOURCE", "-isystem", str(headers)]
    units = [*UNITS, "userland/system/gfxmodes.c", "sys/hal/gfx/v2/caps.c",
             *(f"userland/lib/gfx/v2/{name}.c" for name in
               ("context", "exclusive", "band", "fallback", "queue", "surface", "transfer", "color"))]
    cases = [(units, flags, [f"-DDEPTH={depth}", f"-DEXHAUST={fail}"])
             for depth, fail in ((16, 0), (32, 0), (16, 1))]
    for result in run_cases("gfx2_gf_user_mode", cases, gc_sections=True):
        settle(result, {1: "GF user mode"})


if __name__ == "__main__":
    main(lambda config: None, verify)
