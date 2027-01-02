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
                  ("context", "modekey", "draw_display", "exclusive", "extended", "layers", "queue", "band", "fallback", "surface", "transfer", "color", "affine")]],
               {},
               cflags=("-isystem", str(headers)), gc_sections=True)
