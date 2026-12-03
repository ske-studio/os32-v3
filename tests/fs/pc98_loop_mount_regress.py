"""Check backing lookup and ISO transfer, volume and retry limits."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.pc98_loop_mount import FIXTURE, probe
from tests.support.media import main, require


def verify(config):
    probe(["-DLOOKUP_PROBE"])
    probe(["-DISO_MEDIA_PROBE", "-DISO_REGRESS"])


if __name__ == "__main__":
    main(lambda config: require(FIXTURE), verify)
