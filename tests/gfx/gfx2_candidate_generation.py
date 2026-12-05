"""候補検証と準備拒否で旧表全欄・gen・scan/hold保持、成功公開時だけ新世代で照会再開."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_candidate_generation", [],
        {
            2: "old registration preserved",
            3: "new registration generation",
        }, gc_sections=True)
