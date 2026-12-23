"""Observe SDK operations through the resident service callbacks."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
    host_check("gfx2_draw_l0",
               ["tests/support/fixtures/gfx2/gx_heap.c", "sys/hal/gfx/v2/format.c", "userland/lib/math/trig.c",
                *[f"userland/lib/gfx/v2/{name}.c" for name in
                  ("context", "exclusive", "extended", "layers", "queue", "band", "fallback", "surface", "transfer", "color", "affine")]],
               {1: "mode and borrowed lifetimes", 2: "leave IO closes once with scan held",
                3: "owned band and synchronous readback", 4: "NOSYS discards the unsent queue",
                5: "borrowed fence wait without revalidation", 6: "resident CPU band via service table",
                7: "fixed packed mode through USER and WM",
                8: "mode failure retires candidates only with a known scan",
                9: "lost mode set reads no head and frees no candidate",
                10: "WM requires head zero and USER selects attached head",
                11: "stale flush still unlocks frees and leaves",
                12: "rebind preserves or invalidates GX resources by generation",
                13: "stale GX cannot allocate a candidate or set mode",
                14: "present changes head only on successful mode",
                15: "invalidated GX leaves despite VRAM free failure",
                16: "overlay check and execute order",
                17: "cursor dispatch order",
                18: "overlay failed wait stops dispatch",
                19: "DRAW index colors"},
               cflags=("-isystem", str(headers)), gc_sections=True)
