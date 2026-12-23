"""Run the real builtin router for resident shell and sh on both ABIs."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def run_shell_probe(config, sources, mismatch, *, sync=False):
    ppc = config == "link-sh"
    arch = "powerpc" if ppc else "i386"
    cross = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"])
    cc = cross / "bin" / (arch + "-elf-gcc")
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        roles = ("resident", "sh", "sync") if sync else ("resident", "sh")
        for role in roles:
            exe = Path(tmp) / role
            subprocess.run([cc, "-std=gnu11", "-Os", "-Werror", "-ffreestanding",
                            "-fno-builtin", "-fno-pie", "-nostdlib", "-static",
                            "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                            "-I" + str(fixture / "include"), "-Isys/include", "-Isdk/include",
                            "-Isdk/include/os32", "-Iuserland/shell",
                            *(["-DSHELL_AS_APP"] if role == "sh" else []),
                            *(["-include", "userland/ppc/sh/profile.h"] if role == "sync" else []),
                            *(["-msdata=none", "-msoft-float", "-D__cdecl="] if ppc else []),
                            *sources, fixture / "entry.S", "sys/kern/kstring_c.c",
                            "-lgcc", "-o", exe], check=True)
            rc = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe], timeout=10).returncode
            if rc:
                raise Failure(f"{role}: {mismatch} (probe {rc})")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        run_shell_probe(config, [message_include(tmp), "tests/support/fixtures/input_policy/shell.c"],
                        "shell policy dispatch mismatch", sync=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
