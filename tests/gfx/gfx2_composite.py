"""Exercise the public extension with visible surfaces and a model provider."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_ext2d import verify_ext
from tests.support.media import main


def verify(config):
    verify_ext(config, "gfx2_composite", {2: "component mask rules", 3: "invalid composite fields",
                                          4: "A8 solid and surface", 5: "final quantization",
                                          6: "ARGB1555 transparent color", 7: "planar composite aliases",
                                          8: "public converted COPY", 9: "public converted ROP4",
                                          10: "public composite bytes"})


if __name__ == "__main__":
    main(lambda config: None, verify)
