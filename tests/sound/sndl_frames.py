"""Exercise the frame supply API with a simulated device and observable chip."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    tool = str(Path(os.environ["CROSS_DIR"]) / "bin" / "i386-elf-")
    with tempfile.TemporaryDirectory() as folder:
        elf = Path(folder) / "pcm"
        run(tool + "gcc", "-Os", "-ffunction-sections", "-fdata-sections", "-ffreestanding",
            "-nostartfiles", "-static", "-Wl,--gc-sections,-e,_start", "-I.", "-Isdk/include/os32",
            "-Isdk/include", "-D__cdecl=", "-march=i386",
            "tests/support/fixtures/sndl_frames/feed.c", "userland/lib/snd/mix.c", "-o", elf)
        if subprocess.check_output([tool + "nm", "-u", elf]).strip():
            raise Failure("unresolved PCM probe")
        run(sys.executable, "tools/check_isa386.py", "--integer-only", elf)
        if subprocess.run(["qemu-i386", elf]).returncode:
            raise Failure("frame contract mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
