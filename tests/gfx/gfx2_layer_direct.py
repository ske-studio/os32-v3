"""Check staging against the uncomposed base and the mapped physical pages."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_direct",
        [f"sys/hal/gfx/v2/{name}.c" for name in ("lock", "layer_head", "layer_direct", "layer_present", "format")],
        {1: "base read", 2: "same scan busy", 3: "replace scan mapping",
         4: "composed write", 5: "map failure", 6: "unmap transfer", 7: "retained staging"},
        gc_sections=True, cflags=("-Wl,-e,direct_start",),
    )
