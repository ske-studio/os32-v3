# 期待の出所: POLICY_DEV §1 装置は HAL の口の実装として作る (ユーザー決定 2026-11-14、HAL 中心期は 2026-12-17 に終了)
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main


def verify(config):
    for path, names in (
        ("sys/hal/input/in2_int.h", "park_poll|park_kbd|capture_active|wait_pending|wait_step"),
        ("sys/dev/video/trident/trident_module.c", "appslot_gfx_owner"),
        ("sys/dev/sound/soft_opna/soft_opna.c", "kapi_snd2_dev_count|kapi_snd2_dev_info"),
    ):
        code = re.sub(r"/\*.*?\*/|//[^\n]*", "", Path(path).read_text(), flags=re.S)
        match = re.search(r"\b(" + names + r")\b", code)
        if match:
            raise Failure(f"{path}: HAL bypass {match.group()}")


if __name__ == "__main__":
    main(lambda config: None, verify)
