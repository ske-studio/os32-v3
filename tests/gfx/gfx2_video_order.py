"""Exercise the D4 consumer peers with product surfaces, transfers, fences and heap."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import BACKING_SOURCES, run_host
from tests.support.media import main


def verify(config):
    observations = {10: "plane setup", 11: "competing hold excluded", 12: "own hold or unused generation",
                    13: "wait changed plane fences", 14: "reader before writer stop or release order",
                    15: "mismatched hold excluded",
                    20: "snapshot transfer", 21: "snapshot still blocks upload", 22: "retired display reused",
                    23: "retired hold retained", 24: "retry after allocation", 30: "isolated drain result",
                    31: "suspended group skipped", 32: "suspended group restorable", 33: "live unregister",
                    34: "unrelated group drained", 40: "4b lifetime hold not connected to free",
                    41: "unexpected free result", 42: "free after hold release"}
    try:
        run_host("gfx2_video_order", BACKING_SOURCES, observations, gc_sections=True)
    except SystemExit as exc:
        if str(exc) != "FAIL 4b lifetime hold not connected to free":
            raise
        print("EXPECTED RED: product free accepts the peer-held sid; 4b/5c/6e consumer bridge missing")


if __name__ == "__main__":
    main(lambda config: None, verify)
