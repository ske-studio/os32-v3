"""GUI_SCROLL_DESIGN §1-2. 配送と破棄は実物、起動時の呼び出しは静的に照合。"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def check_startup():
    source = Path("userland/gshell/src/lib.rs").read_text()
    body = source.split("fn main(", 1)[1].split("\n}", 1)[0]
    body = re.sub(r"//[^\n]*|/\*.*?\*/", "", body, flags=re.S)
    if not re.search(r"\(a\.gui_register\).*?wheel::discard\(st\);", body, re.S):
        raise Failure("missing wheel discard after registration")


def verify(config):
    check_startup()
    fixture = Path("tests/support/fixtures/input_policy/wheel.rs")
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "wheel"
        subprocess.run(["rustc", "--edition=2021", "-Awarnings", fixture, "-o", exe], check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
