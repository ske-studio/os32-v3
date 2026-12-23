"""Observe SDK operations through the USER and WM callbacks."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
    host_check("gfx2_video_gx",
               ["tests/support/fixtures/gfx2/gx_heap.c",
                *[f"userland/lib/gfx/v2/{name}.c" for name in
                  ("context", "exclusive", "queue", "surface", "video_draw")]],
               {},
               cflags=("-isystem", str(headers)), gc_sections=True)
