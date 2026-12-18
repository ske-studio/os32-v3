"""Check that the committed CI inputs match the product recipes."""
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.product import product_target
from tests.support.media import PPC, main


def verify(config):
    configs = {"pc98": ("pc98",), "powermac": PPC}[product_target(config)[1]]
    selection = [arg for name in configs for arg in ("--config", name)]
    subprocess.run([sys.executable, "-B", "-m", "tools.ci.config_sources", "--check", *selection], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
