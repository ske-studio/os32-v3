"""Check ATAPI readiness and read retries on the simulated packet bus."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.atapi_mount import FIXTURE, probe
from tests.support.media import main, require


def verify(config):
    probe(regress=True)


if __name__ == "__main__":
    main(lambda config: require(FIXTURE / "mount.c"), verify)
