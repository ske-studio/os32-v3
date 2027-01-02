"""D6 §2 block reconstruction with USER and WM service tables."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_sdk",
        [f"userland/lib/gfx/v2/{unit}.c" for unit in (
            "video_frame", "video_draw", "surface", "transfer", "color",
            "context", "modekey", "draw_display", "exclusive", "queue", "mpeg_block", "mpeg_planes", "mpeg_shape", "mpeg_words", "mpeg_run", "mpeg_idct", "mpeg_cpu")]
        + ["sys/hal/gfx/v2/format.c", "userland/lib/gfx/v2/x86/mpeg_idct_fast.c", "userland/lib/gfx/v2/x86/mpeg_mc_fast.c", "userland/lib/gfx/v2/x86/mpeg_iq_fast.c", "tests/support/fixtures/gfx2/gx_heap.c"],
        {1: "entry", 2: "generation", 3: "plane size", 4: "storage", 5: "level",
         6: "inter", 7: "zero", 8: "placement", 9: "chroma", 10: "WM",
         11: "pending", 12: "retry", 13: "unresolved", 14: "invalid",
         15: "shared", 16: "busy", 17: "diagnostic", 18: "GX", 19: "queue",
         20: "create", 21: "lock"},
        gc_sections=True,
        cflags=("-Wl,--wrap=calloc,--wrap=gfx2_mpeg_items,--wrap=gfx2_draw_close",
                "-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) /
                                "i386-elf/include")),
    )
