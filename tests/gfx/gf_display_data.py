"""Check the GeForce EDID and TV calculations against gf_display_data §6.1."""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_host
from tests.support.media import Failure, make


def symbols(path):
    result = {}
    for line in subprocess.check_output(["nm", "-S", "--defined-only", path], text=True).splitlines():
        fields = line.split()
        if len(fields) in (3, 4):
            size = int(fields[1], 16) if len(fields) == 4 else None
            result.setdefault(fields[-1], []).append((fields[-2], size))
    return result


def verify(config):
    kernel = symbols("build/out/kernel.elf")
    module = symbols("build/out/geforce/geforce.elf")
    for name in ("gf4_range_modes", "gf4_edid_range", "gf4_edid_modes", "gf4_tv_modes", "gf4_tv_state_calc"):
        if name in kernel or name not in module:
            raise Failure(f"wrong placement of {name}")
    if "gf4_state_bind" in kernel or "gf4_state_bind" in module:
        raise Failure("wrong placement of gf4_state_bind")
    if ("display_state" in kernel or "display_state" in module or "gf4_display_state" in kernel
            or module.get("gf4_display_state") != [("B", 25276)]):
        raise Failure("wrong placement or size of display_state")
    if "display_data" in kernel or "svc_display_data" in kernel or [size for _, size in module.get("svc_display_data", [])] != [28]:
        raise Failure("wrong placement or size of display data table")

    run_host("gf_display_data", [
        "sys/dev/video/geforce/edid.c", "sys/dev/video/geforce/tv_data.c",
    ], {
        1: "EDID base", 2: "CTA timings", 3: "EDID rejection",
        4: "TV enumeration", 5: "TV timing", 6: "TV state",
        7: "CTV coefficients", 8: "TV filter coefficients", 9: "TV rejection",
        11: "service wiring",
    }, gc_sections=True, cflags=[
        "-fdata-sections", "-Ibuild/out/geforce", "-Isys/platform/pc98/video/geforce",
    ])


if __name__ == "__main__":
    main(lambda config: make("kernel"), verify)
