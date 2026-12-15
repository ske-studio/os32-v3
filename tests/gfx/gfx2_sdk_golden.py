"""Compare committed SDK pixels on the planar and OF display models."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_sdk import display_check
from tests.support.media import main


def verify(config):
    display_check(config, "gfx2_sdk_golden",
                  ("context", "surface", "queue", "transfer", "color", "fallback", "band", "affine", "canvas200", "raster", "sprite", "text"),
                  extra=("userland/lib/math/trig.c", "lib/utf8.c",
                         "userland/lib/tilemap/tilemap_core.c", "userland/lib/tilemap/tilemap_bg.c",
                         "userland/lib/tilemap/tilemap_compose.c"),
                  cflags=("-Iuserland/lib/gfx", "-Iuserland/lib/asset", "-Isdk/include/os32",
                          "-U_FORTIFY_SOURCE", "-Wl,--wrap=caller_access_get_user",
                          "-Wl,--wrap=ring3_user_range_ok,--wrap=ring3_user_range_writable",))


if __name__ == "__main__":
    main(lambda config: None, verify)
