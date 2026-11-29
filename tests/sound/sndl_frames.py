"""Exercise the frame supply API with a simulated device, the SDK stub and the release OPNA archive."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


ARCHIVE = Path("build/out/opna/pic/target/i386-os32-snd/release/libos32_opna.a")


def probe(name, *inputs):
    tool = str(Path(os.environ["CROSS_DIR"]) / "bin" / "i386-elf-")
    with tempfile.TemporaryDirectory() as folder:
        elf = Path(folder) / name
        run(tool + "gcc", "-Os", "-ffunction-sections", "-fdata-sections", "-ffreestanding",
            "-nostartfiles", "-static", "-Wl,--gc-sections,-e,_start,-z,noexecstack", "-I.", "-Isdk/include/os32",
            "-Isdk/include", "-D__cdecl=", "-march=i386",
            f"tests/support/fixtures/sndl_frames/{name}.c", *inputs, "-o", elf)
        if subprocess.check_output([tool + "nm", "-u", elf]).strip():
            raise Failure("unresolved PCM probe")
        run(sys.executable, "tools/check_isa386.py", "--integer-only", elf)
        if subprocess.run(["qemu-i386", elf]).returncode:
            raise Failure("frame contract mismatch")


def verify(config):
    probe("feed", "userland/lib/snd/mix.c")
    probe("stub")
    run("make", str(ARCHIVE.resolve()))
    probe("opna", ARCHIVE)


if __name__ == "__main__":
    main(lambda config: None, verify)
