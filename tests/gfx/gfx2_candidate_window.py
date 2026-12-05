"""候補窓の末行を公開前に読み、初期化失敗で旧窓の末行とCLIENTを保持."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_candidate_window", ["sys/hal/gfx/sync/sync_write.c"],
        {
            2: "candidate last row",
            3: "old last row",
        }, gc_sections=True)
