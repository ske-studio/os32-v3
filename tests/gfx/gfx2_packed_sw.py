"""Compare DRAW rows with ordinary surfaces through the public HAL entries."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_ext2d import verify_ext
from tests.support.media import main


def verify(config):
    verify_ext(config, "gfx2_packed_sw", {9: "keyed source rows", 11: "readback pitch",
                                          14: "DRAW source head", 15: "packed pixel operations",
                                          17: "INDEX8 MONO foreground", 18: "INDEX8 MONO background",
                                          19: "INDEX8 FILL foreground"})


if __name__ == "__main__":
    main(lambda config: None, verify)
