"""Exercise the command with a recording display stub."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "cli"
        subprocess.run(["gcc", message_include(tmp, external=True), "-Itests/support/fixtures/i18n", "-std=gnu11", "-D__cdecl=", "-I.", "-Isdk/include/os32",
                        "tests/support/fixtures/osriview_result/cli.c", "-o", exe], check=True)

        def check(args, rc, status, out, err, scenario=0):
            proc = subprocess.run([exe, str(scenario), str(rc), *args], capture_output=True, text=True)
            if (proc.returncode, proc.stdout, proc.stderr) != (status, out, err):
                raise Failure(f"osriview {args} rc={rc}: {proc.returncode} {proc.stdout!r} {proc.stderr!r}")

        path = "/tmp/sample.osri"
        for args in [[], [""], [path, "1", "2"]]:
            check(args, 0, 1, "output\n", "usage: osriview path [seconds]\n")
        for value in ["", "0", "121", "-1", "1x", "4294967297"]:
            check([path, value], 0, 1, "output\n", "usage: osriview path [seconds]\n")
        for value, ms in [("1", 1000), ("120", 120000)]:
            check([path, value], 0, 0, f"enter\nshow\n{path} {ms}\nleave\noutput\nosriview: finished\n", "")
        for rc, message in [(0, "finished"), (1, "cancelled"), (-9, "invalid path or image"),
                            (-2, "file not found"), (-1, "I/O error"), (-4, "insufficient resources"),
                            (-10, "display unsupported"), (-17, "display busy"), (-14, "try again")]:
            line = f"osriview: {message}\n"
            for scenario in range(3):
                unbind = "unbind\n" if scenario == 2 else ""
                trace = f"enter\nshow\n{unbind}{path} 30000\nleave\noutput\n"
                check([path], rc, int(rc < 0), trace + (line if rc >= 0 else ""),
                      line if rc < 0 else "", scenario)
        check([path], 0, 1, "enter\noutput\n", "osriview: display busy\n", 3)


if __name__ == "__main__":
    main(lambda config: None, verify)
