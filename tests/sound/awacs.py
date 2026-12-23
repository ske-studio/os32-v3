"""PPC_SOUND_DESIGN §9-1. Execute the BE staging path with 32-bit words."""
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
        exe = Path(tmp) / "awacs"
        subprocess.run(["gcc", "-m32", "-std=gnu11", "-O2", "-ffreestanding",
                        "-nostdlib", "-static", "-fno-pie", "-no-pie", "-fno-stack-protector",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-D__cdecl=", "-U__BYTE_ORDER__", "-D__BYTE_ORDER__=__ORDER_BIG_ENDIAN__",
                        "-Itests/support/fixtures/awacs", "-Itests/support/fixtures/pcm_route",
                        "-I.", *include_flags(ROOT), "tests/support/fixtures/awacs/model.c",
                        "sys/kern/kstring_c.c",
                        *[f"sys/dev/sound/awacs/awacs_{name}.c" for name in ("body", "hw", "codec")],
                        *[f"sys/hal/sound/snd2_{name}.c" for name in
                          ("reg", "caps", "stream", "stg", "seg")], "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True, timeout=15)


if __name__ == "__main__":
    main(lambda config: None, verify)
