"""Check repeated registration and scanout lifetime across GF fallback."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check

if __name__ == "__main__":
    host_check("gfx2_register_twice", [
        "sys/hal/gfx/v2/enum.c", "sys/hal/gfx/v2/backend_reg.c", "sys/hal/gfx/v2/display.c",
        "sys/hal/gfx/v2/v1_bridge.c", "sys/hal/gfx/v2/surface.c", "sys/hal/gfx/v2/fence.c", "sys/hal/gfx/v2/a0_weak.c",
        "sys/dev/video/geforce/gf_v2_ops.c", "sys/dev/video/geforce/gf_v2_preflight.c", "sys/dev/video/geforce/gf_v2_tables.c", "sys/dev/video/geforce/accel_surface.c", "sys/dev/video/geforce/gf_v2_life.c",
    ], {1: "repeated registration", 2: "active fallback", 3: "confirmed stop",
        4: "unconfirmed stop", 5: "alias rebind", 6: "held alias", 7: "full alias table", 8: "replacement alias",
        9: "full table preserves old alias", 10: "retired alias still public",
        11: "fallback console after failed switch",
        12: "revoke failure returns replacement slot", 13: "fixed scan display sid"}, gc_sections=True)
