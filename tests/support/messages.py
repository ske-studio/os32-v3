"""Generate the common catalogue for probes compiling shell sources."""
from pathlib import Path
import subprocess
import sys


def message_include(out, external=False):
    args = ["--root", "os32-userland", "--common", "assets/i18n"] if external else []
    subprocess.run([sys.executable, "tools/gen_messages.py", "--out", out, *args], check=True)
    return "-I" + str(Path(out) / "gen/i18n")
