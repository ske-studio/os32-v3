"""Exercise a partial GeForce completion through the public HAL fence API."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_fault_refresh",
               ["sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c", "sys/dev/video/geforce/gf_v2_fence.c"],
               {1: "GeForce partial completion lost", 2: "failure lower bound lost",
                3: "new failure outside requested fence", 4: "known failure refreshed"},
               gc_sections=True)
