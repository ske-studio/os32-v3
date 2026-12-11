"""Check the GeForce EDID and TV calculations against gf_display_data §6.1."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gf_display_data", [
        "sys/dev/video/geforce/edid.c", "sys/dev/video/geforce/tv_data.c",
    ], {
        1: "EDID base", 2: "CTA timings", 3: "EDID rejection",
        4: "TV enumeration", 5: "TV timing", 6: "TV state",
        7: "CTV coefficients", 8: "TV filter coefficients", 9: "TV rejection",
    })
