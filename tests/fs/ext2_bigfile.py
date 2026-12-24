"""Check sparse triple-indirect mappings on HD and a nested loop volume."""
import os
import struct
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.fs.ext2_free_run import run_disk
from tests.support.media import Failure, main


def verify(config):
    run_disk("bigfile.c", include_file=True,
             extra_sources=("sys/dev/block/loop_dev.c", "sys/dev/block/ext2_medium_loop.c"))

    actual = struct.unpack("<5I", run_disk("blocks4.c"))
    print("4 KiB workspace bytes", actual[-1])
    image = Path(os.environ["OS32_VERIFY_OUT"]) / "reference"
    subprocess.run(["mke2fs", "-qFt", "ext2", "-b", "4096", "-O",
                    "none,filetype,sparse_super", image, "131328"], check=True)
    with image.open("rb") as f:
        def word(offset):
            f.seek(offset)
            return int.from_bytes(f.read(4), "little")
        if (actual[:4] != tuple(map(word, (1044, 1056, 4096, 4128))) or
                word(1024 + 56) & 0xffff != word(32768 * 4096 + 56) & 0xffff or
                word(4096) != word(32769 * 4096)):
            raise Failure("FAIL reference geometry")


if __name__ == "__main__":
    main(lambda config: None, verify)
