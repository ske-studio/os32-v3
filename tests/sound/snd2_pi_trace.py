"""Exercise playback IRQ, tick, refill outcomes and the diagnostic's binary capture."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        exe = Path(folder) / "trace"
        flags = ["-std=gnu11", "-O2", "-ffunction-sections", "-fdata-sections",
                 "-Wl,--gc-sections", "-D__cdecl=", "-I."]
        codec = Path("sys/dev/sound/cs4231")
        fixture = Path("tests/support/fixtures/pcm_route")
        subprocess.run(["gcc", *flags, "-DSND2_REFILL_DIAG", "-I" + str(fixture),
                        *include_flags(ROOT), fixture / "pi_trace.c", codec / "pcm_cs4231_math.c",
                        "sys/platform/pc98/legacy/v86_pic.c", codec / "pcm_hw.c", *[f"sys/hal/sound/snd2_{name}.c" for name in
                        ("reg", "caps", "stream", "seg", "stg")], "-o", exe], check=True)
        subprocess.run(["qemu-x86_64", exe], check=True)
        cross = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        subprocess.run([cross, *flags, "-Isdk/include/os32", "-Isdk/include", "-nostartfiles",
                        "-static", "-Wl,-e,_start", "tests/support/fixtures/sndl_soft_feed/pi_dump.c",
                        "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
