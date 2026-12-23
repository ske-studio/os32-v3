"""Check stereo values at the OPNA mixer and PCM byte boundaries."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, run


def verify(config):
    pc = config == "pc98"
    cpu = "i386" if pc else "powerpc"
    tool = str(Path(os.environ["CROSS_DIR" if pc else "PPC_CROSS_DIR"]) / "bin" / (cpu + "-elf-"))
    with tempfile.TemporaryDirectory() as folder:
        elf = Path(folder) / "pcm"
        run(tool + "gcc", "-Os", "-ffunction-sections", "-fdata-sections", "-ffreestanding",
            "-nostdlib", "-Wl,--gc-sections,-e,_start", "-I.", "-Isdk/include/os32",
            "-Isdk/include", "-D__cdecl=", *(["-march=i386"] if pc else ["-msdata=none"]),
            "-Isys/include", "-Isys/kern", "sys/hal/sound/snd2_stg.c",
            "tests/support/fixtures/sndl_pcm_le/stereo.c", "userland/diag/pcm_test.c",
            "tests/support/fixtures/sndl_pcm_le/probe.c", "userland/lib/snd/mix.c", "-lc", "-lgcc", "-o", elf)
        if subprocess.check_output([tool + "nm", "-u", elf]).strip():
            raise Failure("unresolved PCM probe")
        if pc:
            run(sys.executable, "tools/check_isa386.py", "--integer-only", elf)
        if subprocess.run(["qemu-i386" if pc else "qemu-ppc", elf]).returncode:
            raise Failure("stereo s16le mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
