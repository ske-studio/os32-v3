"""Check sparse triple-indirect mappings on HD and a nested loop volume."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.ext2_free_run import run_disk
from tests.support.media import main


def verify(config):
    run_disk("bigfile.c", include_file=True,
             extra_sources=("sys/dev/block/loop_dev.c", "sys/dev/block/ext2_medium_loop.c"))


if __name__ == "__main__":
    main(lambda config: None, verify)
