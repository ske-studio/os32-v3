"""Check the static MPEG diagnostics in the PC-98 link maps and OS32X images."""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "sdk")]
from os32x_hdr import OS32X_MAGIC, OS32X_FLAG_GFX, parse_header
from tests.support.media import Failure, main, make, require


def build(config):
    make("gfxdiag-mpeg")


def verify(config):
    make("-W", "sdk/mkos32x.py", "gfxdiag-mpeg")
    for child in ("mpegcs", "mpegrs"):
        base = Path("userland/diag") / child
        link_map = base.with_suffix(".map")
        image = base.with_suffix(".bin")
        require(link_map)
        require(image)
        linked = link_map.read_text()
        for obj in ("mpeg_block.o", "mpeg_idct.o"):
            if f"({obj})" not in linked:
                raise Failure(f"{child} missing {obj}")
        header = parse_header(image.read_bytes())
        if header["magic"] != OS32X_MAGIC or not header["flags"] & OS32X_FLAG_GFX:
            raise Failure(f"{child} missing GFX")
        if header["shlib_protocol"] != 0:
            raise Failure(f"{child} requires shlib")


if __name__ == "__main__":
    main(build, verify)
