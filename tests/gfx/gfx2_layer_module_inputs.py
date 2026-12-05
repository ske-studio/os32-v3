"""Exercise each module's actual ABI generator after a shared header change."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    header = "sys/include/gfx_hal.h"
    with tempfile.TemporaryDirectory(dir=".") as tmp:
        output = Path(tmp).resolve().relative_to(Path.cwd())
        for module in ("cirrus", "trident", "geforce"):
            target = output / module / f"{module}_imports.json"
            cmd = ["make", "-s", f"BUILD_OUT={output}", str(target)]
            subprocess.run(cmd, check=True)
            before = target.stat().st_mtime_ns
            subprocess.run([*cmd, "-W", header], check=True)
            if target.stat().st_mtime_ns <= before:
                raise Failure(f"{module} ABI header dependency")
    print("5b deferred: layer ABI header and three loader candidate tables")


if __name__ == "__main__":
    main(lambda config: None, verify)
