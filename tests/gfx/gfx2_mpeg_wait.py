"""共有 plane の writer と reader を各1回待つ。writer 故障時には LOST で reader を待たず反対 field の番兵を保存する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_wait",
        [
            "sys/hal/gfx/v2/fence.c",
            "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/video_caps.c",
            "sys/hal/gfx/v2/a0_weak.c",
            "sys/hal/gfx/v2/reserved_caps.c",
            "sys/kern/exec/shell_service.c",
        ],
        {
            1: "shared plane reader dependency",
            2: "reader waited after writer IO",
            3: "MPEG reserved entry side effects",
        },
        gc_sections=True,
        cflags=("-Wl,-e,mpeg_wait_start", "-fno-optimize-sibling-calls",),
    )
