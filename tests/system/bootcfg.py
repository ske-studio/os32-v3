"""Exercise the JSON boot settings with the real PPC floppy input and a fake VFS."""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.messages import message_include
from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "bootcfg"
        for machine in ("pc98", "powermac"):
            subprocess.run(["cc", "-std=gnu11", "-O2", "-ffreestanding", "-D__cdecl=",
                            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            "-I.", message_include(tmp), "-Isys/include", "-Isdk/include", "-Isdk/include/os32",
                            "-Iuserland/lib", "-Isys/platform/" + machine,
                            *(["-DEXPECT_POWERMAC"] if machine == "powermac" else []),
                            "tests/support/fixtures/bootcfg/shell.c", "userland/shell/bootcfg.c",
                            "userland/lib/msg/os32_msg.c",
                            "-o", exe], check=True)
            rc = subprocess.run([exe]).returncode
            if rc:
                raise Failure(f"bootcfg shell failed for {machine} at line {rc}")
        subprocess.run(["cc", "-std=gnu11", "-ffreestanding", "-no-pie", "-O2",
                        "-D__cdecl=", "-DNDEBUG", *include_flags(ROOT),
                        "tests/support/fixtures/bootcfg/main.c", "sys/kern/init/sysconfig.c",
                        "lib/bootjson.c", "lib/corejson/core_json.c", "sys/kern/kstring_c.c",
                        "-o", exe], check=True)
        cfg = Path("assets/ppc-fd-system.cfg")
        rc = subprocess.run([exe, cfg.read_text()]).returncode
        if rc:
            raise Failure(f"bootcfg observation failed at main.c line {rc}")


if __name__ == "__main__":
    main(lambda config: None, verify)
