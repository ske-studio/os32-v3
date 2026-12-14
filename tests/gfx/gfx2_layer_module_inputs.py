"""Exercise each module's actual ABI generator after a shared header change."""
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    with tempfile.TemporaryDirectory(dir=".") as tmp:
        output = Path(tmp).resolve().relative_to(Path.cwd())
        for module in ("cirrus", "trident", "geforce"):
            target = output / module / f"{module}_imports.json"
            cmd = ["make", "-s", f"BUILD_OUT={output}", str(target)]
            subprocess.run(cmd, check=True)
            headers = ["draw_bind.h"]
            if module != "cirrus":
                headers.append("layer_private.h")
            for header in headers:
                before = target.stat().st_mtime_ns
                subprocess.run([*cmd, "-W", f"sys/hal/gfx/v2/{header}"], check=True)
                if target.stat().st_mtime_ns <= before:
                    raise Failure(f"{module} ABI header dependency {header}")


if __name__ == "__main__":
    main(lambda config: None, verify)
