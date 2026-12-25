"""Run the real builtin router for resident shell and sh on both ABIs."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tools.deploy_manifests import test_scripts
from tests.support.messages import message_include
from tests.support.media import Failure, main


def run_shell_probe(config, sources, mismatch, *, sync=False, app_only=False):
    ppc = config == "link-sh"
    arch = "powerpc" if ppc else "i386"
    cross = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"])
    cc = cross / "bin" / (arch + "-elf-gcc")
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        roles = ("resident", "sh", "sync") if sync else ("resident", "sh")
        for role in roles:
            if app_only and role != "sh":
                continue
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
        messages = message_include(tmp)
        rows = [dict(host=name, guest=name, tags=["test"], run=name,
                     **{"class": "kernel"}) for name in ("first", "mark")]
        try:
            list(test_scripts([{**rows[0], "class": "unknown"}]))
        except ValueError:
            pass
        else:
            raise Failure("unknown guest class accepted")
        [(group, script)] = test_scripts(rows)
        (Path(tmp) / "suite.inc").write_text(",\n".join(map(json.dumps, script.splitlines())))
        run_shell_probe(config, [messages, "tests/support/fixtures/input_policy/shell.c"],
                        "shell policy dispatch mismatch", sync=True)
        platform = "powermac" if config == "link-sh" else "pc98"
        run_shell_probe(config, [messages, "-I" + tmp, "-I.", "-Isys/platform/" + platform,
                                 "tests/support/fixtures/input_policy/terminal.c"],
                        "terminal interrupt mismatch", app_only=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
