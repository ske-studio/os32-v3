"""Exercise resident display policy with an inactive graphics device."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx_provider_boundary", ["sys/platform/pc98/gfx_selector.c", "sys/kern/exec/appslot.c"],
               {1: "planar capacity", 2: "short plane", 3: "packed capacity",
                4: "inactive foreground poll", 5: "owner exit", 6: "font unavailable"},
               gc_sections=True, cflags=["-D__cdecl=", "-fdata-sections", "-Itests/support/fixtures/input_policy"])
