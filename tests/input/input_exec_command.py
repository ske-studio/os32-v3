"""Exercise builtin interruption in the resident shell and external sh."""
from pathlib import Path
import sys
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_shell_policy import run_shell_probe
from tests.support.media import Failure, main
from tests.support.product import recipes


def verify(config):
    sys.path.insert(0, str(Path("tools").resolve()))
    from serialfs_host import HostFS, KIND_OTHER
    with tempfile.TemporaryDirectory() as root:
        (Path(root) / "dest").symlink_to("missing")
        for secure in (False, True):
            fs = HostFS(root, secure=secure)
            try:
                if fs.stat(b"/dest")[1][0] != KIND_OTHER:
                    raise Failure("dangling destination")
            except FileNotFoundError:
                raise Failure("dangling destination") from None
            finally:
                fs.close()
    fixture = Path("tests/support/fixtures/input_policy")
    recipe = next(args for source, args in recipes(config)[0].values()
                  if source == "sys/kern/exec/exec.c")
    with tempfile.TemporaryDirectory() as tmp:
        objects = []
        for source in (fixture / "pc98_stop.c", fixture / "list_scan.c",
                       Path("sys/kapi/kapi_generated.c"), Path("sys/kern/kstring.c")):
            obj = Path(tmp) / (source.stem + ".o")
            subprocess.run([recipe[0], "-I" + str(fixture), "-I.", "-Os", "-std=gnu11",
                            "-ffreestanding", "-fno-builtin", "-fno-pie", "-ffunction-sections",
                            "-fdata-sections", *(arg for arg in recipe if arg.startswith(("-I", "-D"))),
                            "-c", source, "-o", obj], check=True)
            objects.append(obj)
        run_shell_probe(config, ["-I.", "-Isys/platform/pc98", fixture / "command.c",
                                 fixture / "stop_prompt.c", fixture / "transfer.c", "-Iuserland/lib", *objects,
                                 "userland/lib/rt/ls.c", "-Wl,--wrap=ring3_call_from_user",
                                 "-Wl,--wrap=ring3_fault_kill",
                                 *sorted(Path("userland/shell").glob("hwb_*.c"))],
                        "builtin interrupt mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
