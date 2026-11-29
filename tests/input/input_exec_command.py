"""Exercise builtin interruption in the resident shell and external sh."""
from pathlib import Path
import sys
import subprocess
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_shell_policy import run_shell_probe
from tests.support.media import main
from tests.support.product import recipes


def verify(config):
    fixture = Path("tests/support/fixtures/input_policy")
    recipe = next(args for source, args in recipes(config)[0].values()
                  if source == "sys/kern/exec/exec.c")
    with tempfile.TemporaryDirectory() as tmp:
        stop = Path(tmp) / "stop.o"
        subprocess.run([recipe[0], "-I" + str(fixture), "-I.", "-Os", "-std=gnu11",
                        "-ffreestanding", "-fno-builtin", "-fno-pie", "-ffunction-sections",
                        "-fdata-sections", *(arg for arg in recipe if arg.startswith(("-I", "-D"))),
                        "-c", fixture / "pc98_stop.c", "-o", stop], check=True)
        run_shell_probe(config, ["-I.", "-Isys/platform/pc98", fixture / "command.c", stop,
                                 *sorted(Path("userland/shell").glob("hwb_*.c"))],
                        "builtin interrupt mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
