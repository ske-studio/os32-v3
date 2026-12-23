"""Generate the common catalogue for probes compiling shell sources."""
from pathlib import Path
import subprocess
import sys


def message_include(out):
    subprocess.run([sys.executable, "tools/gen_messages.py", "--out", out], check=True)
    return "-I" + str(Path(out) / "gen/i18n")
