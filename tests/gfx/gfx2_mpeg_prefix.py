"""HW prefix の次の emit が副作用前 INVAL。実 submit が done=1、prefix f=21、kick 1回を返す。実 gfx2_extended で単独の MPEG 記録を全長で拒否する。"""
from pathlib import Path
import os
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_prefix",
        [*BACKING_SOURCES, *[f"sys/hal/gfx/v2/{unit}.c" for unit in (
            "session", "enum", "modeset", "draw_bind", "draw_dirty", "window_copy",
            "palette_state", "caps", "cursor_layer")], "sys/hal/gfx/palette.c", "sys/hal/gfx/v2/extended.c", "sys/hal/gfx/v2/video_caps.c",
         "sys/kern/exec/shell_service.c", "userland/lib/math/trig.c", "tests/support/fixtures/gfx2/gx_heap.c", "userland/lib/gfx/v2/x86/mpeg_idct_fast.c", "userland/lib/gfx/v2/x86/mpeg_mc_fast.c", "userland/lib/gfx/v2/x86/mpeg_iq_fast.c",
         *[f"userland/lib/gfx/v2/{name}.c" for name in ("context", "modekey", "draw_display", "exclusive","layers","surface","color","transfer","queue","band", "fallback","affine","raster","canvas200","mpeg_block", "mpeg_planes","mpeg_shape","mpeg_words", "mpeg_run","mpeg_idct","mpeg_cpu")]],
        {
            1: "INVAL prefix fence or kick",
            2: "MPEG reserved length",
            3: "WM ownership and fence synchronization",
            23: "GX capacity flush",
            24: "GX explicit flush",
            25: "borrowed GX waits for its issuing registration",
            26: "session_info and SDK caps rollback",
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
            41: "SDK VRAM candidate PUT through check_actual",
            42: "SDK mode retries borrowed work-band unlock",
            43: "planar device registration and DRAW bind",
            44: "invalid bundle changed DRAW or dirty",
            45: "keyed HOSTDATA intervals",
            46: "partial present order and retry",
            47: "window replacement and atomic validation",
            48: "window copy, present and free",
            49: "two pattern updates in one batch",
            50: "READBACK feeds keyed HOSTDATA",
            51: "window surface to planar DRAW copy",
            52: "dense dirty region commits once",
            53: "standalone keyed queries never submit",
            55: "borrowed MPEG reconstruction",
            56: "last plane format",
            57: "raw writer",
            54: "raw pattern batch stays indivisible",
        },
        gc_sections=True,
        cflags=("-U_FORTIFY_SOURCE", "-isystem", str(Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"),
                "-Wl,-e,mpeg_start", "-fno-optimize-sibling-calls",
                "-Wl,--wrap=caller_access_get_user",),
    )
