"""Run the real HW-BASIC script and the PC-98 transfer against separate models."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main

FIX = Path("tests/support/fixtures/hwb_iotime")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        # Put the translation unit beside the fake include path, away from
        # the real quoted asm and generated import headers.
        transfer = work / "hwb_iotime.c"
        shutil.copyfile("sys/platform/pc98/kdebug/hwb_iotime.c", transfer)
        script = Path("userland/diag/hw/ide_time.hwb").read_bytes()
        (work / "script.h").write_text("static const char script[] = {" +
                                       ",".join(map(str, script)) + "};\n")
        for model, sources in [
            ("shell", ["userland/shell/hwb_parse.c", "userland/shell/hwb_exec.c",
                       "userland/shell/hwb_log.c", "sys/kern/kdebug/hwb_access.c"]),
            ("bus", [transfer]),
        ]:
            exe = work / model
            subprocess.run([Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc",
                            "-O2", "-std=gnu11", "-static", "-nostdlib", "-ffreestanding",
                            "-I" + str(FIX), "-I" + tmp, "-I.",
                            "-Isys/include", "-Isys/platform/pc98", "-Isdk/include/os32",
                            "-Iuserland/shell", FIX / (model + ".c"), *sources,
                            "-lgcc", "-o", exe], check=True)
            subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
