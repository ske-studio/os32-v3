"""共有 plane の writer と reader を各1回待つ。raw gfx2_extended の予約を確認する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_wait",
        [
            "tests/support/fixtures/gfx2/layer_unused.c",
            "sys/hal/gfx/v2/fence.c",
            "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/video_caps.c",
            "sys/hal/gfx/v2/a0_weak.c",
            "sys/kern/exec/shell_service.c",
        ],
        {
            1: "shared plane reader dependency",
            3: "MPEG reserved entry side effects",
        },
        gc_sections=True,
        cflags=("-Wl,-e,mpeg_wait_start", "-fno-optimize-sibling-calls",),
    )
