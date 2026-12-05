"""HW prefix の次の emit が副作用前 INVAL。実 submit が done=1、prefix f=21、kick 1回を返す。実359で既存の8B予約と将来の412Bを区別する。"""
from pathlib import Path
import os
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_prefix",
        [*BACKING_SOURCES, "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/reserved_caps.c",
         "sys/kern/exec/shell_service.c", "userland/lib/math/trig.c", "tests/support/fixtures/gfx2/gx_heap.c",
         *[f"userland/lib/gfx/v2/{name}.c" for name in ("context","surface","color","transfer","queue","affine","raster","canvas200")]],
        {
            1: "INVAL prefix fence or kick",
            2: "MPEG reserved length",
            3: "WM reserved synchronization",
            23: "GX capacity flush",
            24: "GX explicit flush",
            25: "borrowed GX waits for its issuing registration",
            26: "reserved session_info rolls back SDK enter",
            27: "SDK PUT pixels through submit",
            28: "SDK MONO pixels through submit",
            29: "SDK ALPHA pixels through submit",
            30: "SDK single color key through submit",
            31: "SDK default logical color on TrueColor",
            32: "SDK effective quantization on INDEX8",
            33: "SDK exact 8192 byte batch",
            34: "SDK padded row split",
            35: "SDK raster color boundary",
            36: "SDK asymmetric rotation intervals",
            37: "SDK 200 line canvas last row",
            38: "SDK flush partial INVAL",
            39: "SDK GET partial IO",
            40: "SDK mode retries work-band unlock",
            41: "SDK VRAM candidate PUT through submit",
            42: "SDK mode retries borrowed work-band unlock",
        },
        gc_sections=True,
        cflags=("-U_FORTIFY_SOURCE", "-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"),
                "-Wl,-e,mpeg_start", "-fno-optimize-sibling-calls",
                "-Wl,--wrap=caller_access_get_user",),
    )
