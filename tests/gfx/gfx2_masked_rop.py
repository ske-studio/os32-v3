"""Exercise the public extension with visible surfaces and a model provider."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_ext2d import verify_ext
from tests.support.media import main


def verify(config):
    verify_ext(config, "gfx2_masked_rop",
               {2: "partial mask bypass", 3: "physical and current caps", 4: "registered hardware and wait",
                5: "invisible surface routing", 6: "empty mask validation", 7: "packed DRAW rejection",
                8: "masked line pixels", 9: "overlapping keyed copy", 10: "masked fill and copy",
                11: "planar masked ROP aliases"},
               ["sys/dev/video/geforce/gf_v2_preflight.c", "sys/hal/gfx/v2/packed_sw.c"])


if __name__ == "__main__":
    main(lambda config: None, verify)
