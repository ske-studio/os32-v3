"""HW prefix の次の emit が副作用前 INVAL。実 submit が done=1、prefix f=21、kick 1回を返す。実359で既存の8B予約と将来の412Bを区別する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_prefix",
        [*BACKING_SOURCES, "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/reserved_caps.c",
         "sys/kern/exec/shell_service.c"],
        {
            1: "INVAL prefix fence or kick",
            2: "MPEG reserved length",
            3: "WM reserved synchronization",
        },
        gc_sections=True,
        cflags=("-Wl,-e,mpeg_start", "-fno-optimize-sibling-calls",
                "-Wl,--wrap=caller_access_get_user",),
    )
