"""Read the configured virtual CD through the connected mac99 shell."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.ppc_netcd import Failure, connected, media


if __name__ == "__main__" and sys.argv[2] == "verify":
    try:
        connected(media("connected"))
    except Failure as exc:
        print(exc)
        sys.exit(1)
