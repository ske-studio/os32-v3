"""現役切替後の旧世代・現世代、OK/LOST/LOST_HELD、未登録で実 gfx2_extended/gfx2_ext_capsを呼び、戻り値・コピー件数・四つ組と前後の番兵を照合する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_reserved_status",
        [
            "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/video_caps.c",
            "sys/hal/gfx/v2/a0_weak.c",
            "sys/hal/gfx/v2/reserved_caps.c",
            "sys/kern/exec/shell_service.c",
        ],
        {
            1: "reserved command status or input reads",
            2: "reserved query status or output writes",
            3: "reserved output sentinel",
            4: "reserved fence side effect",
            5: "provider capability routing",
            7: "overlay length read residual",
            8: "overlay state changed",
        },
        gc_sections=True,
        cflags=("-Wl,--wrap=gfx2_reserved_caps", "-fno-optimize-sibling-calls"),
    )
