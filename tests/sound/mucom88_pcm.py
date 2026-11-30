"""Upload through the actual chip queue with no PCM space and compare all RAM."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run

ARCHIVE = Path("build/out/opna/pic/target/i386-os32-snd/release/libos32_opna.a")


def verify(config):
    run("make", str(ARCHIVE.resolve()))
    with tempfile.TemporaryDirectory() as tmp:
        elf = Path(tmp)/"upload"
        cc = Path(os.environ["CROSS_DIR"])/"bin/i386-elf-gcc"
        run(cc, "-Os", "-ffunction-sections", "-fdata-sections", "-nostartfiles",
            "-Wl,--gc-sections,-e,_start", "-I.", "-Isdk/include", "-Isdk/include/os32",
            "-march=i386", "tests/support/fixtures/mucom88/pcm_upload.c", ARCHIVE, "-o", elf)
        result = subprocess.run(["qemu-i386", elf], capture_output=True)
        if result.returncode:
            raise Failure(result.stderr.decode())


if __name__ == "__main__":
    main(lambda config: None, verify)
