"""Exercise fragmented ext2 writes across bitmap and indirect boundaries."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.ext2_free_run import run_disk
from tests.support.media import main


def verify(config):
    run_disk("big.c")
    run_disk("large.c")


if __name__ == "__main__":
    main(lambda config: None, verify)
