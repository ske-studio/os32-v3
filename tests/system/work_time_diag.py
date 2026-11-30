"""Run the dispatcher and monotonic clock with controlled provider samples."""
import os
import re
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.input.input_policy_abi import build
from tests.support.fixtures.input_policy.loader import run
from tests.support.media import Failure, main
from tests.support.product import flags


def verify_clock_results(folder):
    # GCC records a discarded call result as a NULL destination. Check the
    # optimized product code, including calls across the clock's two files.
    math_dump, = folder.glob("account-time_math.c.*.optimized")
    clock_dump, = folder.glob("account-ktime.c.*.optimized")
    math = math_dump.read_text()
    discarded = set(re.findall(r"gimple_call <([^,]+), NULL[,>]", math + clock_dump.read_text()))
    for function in math.split(";; Function ")[1:]:
        name = function.split()[0]
        if name in discarded and re.search(r"gimple_return <(?!NULL>)[^>]+>", function):
            raise Failure(f"product regression flag: discarded result of {name}")


def verify(config):
    ppc = config == "link-sh"
    prefix = "powerpc" if ppc else "i386"
    tool = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"]) / "bin"
    variable = "KB_INC" if ppc else "INC_KERNEL"
    includes = subprocess.check_output(["make", "-s", "--no-print-directory", *flags(config),
        "--eval=clock-includes: ; @echo $(" + variable + ")", "clock-includes"], text=True).split()
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as temp:
        folder = Path(temp)
        exe = folder / "account"
        for diagnostic in (False, True):
            compile_args = [tool / (prefix + "-elf-gcc"), "-Os", "-ffunction-sections",
                "-fdata-sections", "-ffreestanding", "-nostdlib", "-static", "-Wl,--gc-sections",
                "-D__cdecl=", *(["-msdata=none", "-msoft-float"] if ppc else []),
                *(["-DWORK_TIME_DIAG"] if diagnostic else []), "-I" + str(fixture), "-I.",
                *includes, fixture / "entry.S",
                "sys/kern/time/ktime.c", "sys/kern/time/time_math.c"]
            subprocess.run([*compile_args, "-fdump-tree-optimized-raw", "tests/support/fixtures/work_time/account.c", "sys/kern/io_policy.c",
                "sys/kern/kstring_c.c", "-lgcc", "-o", exe], check=True)
            rc = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe]).returncode
            if rc:
                raise Failure(f"accounting probe {rc}")
            symbols = subprocess.check_output([tool / (prefix + "-elf-nm"), exe], text=True)
            if not diagnostic:
                verify_clock_results(folder)
            if not diagnostic and any(line.split()[-1].split(".")[0] in ("ktime_clamp_count", "stats")
                                      for line in symbols.splitlines()):
                raise Failure("product accounting storage")
            if not ppc:
                subprocess.run([*compile_args, "tests/support/fixtures/work_time/pit_resume.c",
                    "sys/platform/pc98/pit_time.c", "-lgcc", "-o", exe], check=True)
                rc = subprocess.run(["qemu-i386", exe]).returncode
                if rc:
                    raise Failure(f"PIT resume probe {rc}")
        if run(config, folder, diagnostic=True):
            raise Failure("parent accounting interval")


if __name__ == "__main__":
    main(build, verify)
