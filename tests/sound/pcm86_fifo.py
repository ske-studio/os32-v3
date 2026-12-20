"""Exercise the 86 backend and real stream HAL against the A0 FIFO model."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "fifo"
        subprocess.run(["gcc", "-std=gnu11", "-O2", "-ffunction-sections", "-fdata-sections",
                        "-Wl,--gc-sections", "-D__cdecl=", "-Itests/support/fixtures/pcm_route",
                        "-I.", *include_flags(ROOT), "tests/support/fixtures/pcm86_fifo/model.c",
                        "sys/dev/sound/pcm86/pcm86_io.c", "sys/dev/sound/pcm86/pcm86_hw.c",
                        "sys/dev/sound/fm/opn_chip.c", "sys/dev/sound/fm/fm_adpcm.c",
                        *[f"sys/hal/sound/snd2_{name}.c" for name in
                          ("reg", "chip", "caps", "stream", "stg", "seg", "v1")], "-o", exe], check=True)
        subprocess.run(["qemu-x86_64", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
