"""D3 F-3a. Observe SDK dispatch, then drive the real sparse HAL transfers."""
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_ext2d import verify_ext
from tests.support.media import main


def verify(config):
    units = ["-Wl,--wrap=gx_ext_fallback",
             *[f"userland/lib/gfx/v2/{unit}.c" for unit in
               ("context", "exclusive", "queue", "surface", "transfer", "color", "extended", "band", "fallback")]]
    if config == "pc98":
        headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
        units.extend(["-U_FORTIFY_SOURCE", "-isystem", str(headers)])
    verify_ext(config, "gfx2_gx_extended",
               {1: "WM dispatch and synchronization", 2: "USER dispatch and binding",
                3: "extension surface roles", 4: "extension error and fallback",
                5: "failed synchronization", 6: "sparse extension replay",
                7: "unissued extension fallback"}, units)


if __name__ == "__main__":
    main(lambda config: None, verify)
