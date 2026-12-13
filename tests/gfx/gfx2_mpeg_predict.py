"""D6 §5 prediction from resolved component views."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_mpeg_predict", ["userland/lib/gfx/v2/mpeg_predict.c"],
        {1: "half sample", 2: "average", 3: "edge", 4: "field",
         5: "split", 6: "dual prime", 7: "NV12", 8: "coded width"},
    )
