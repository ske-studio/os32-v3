"""LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ)"""
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.system.nic_dispatch import verify
from tests.support.media import main


if __name__ == "__main__":
    main(lambda config: None, verify)
