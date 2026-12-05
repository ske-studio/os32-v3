"""reset の鍵バイト途中に IO を投入し六つの DAC 値、論理鍵、次の put の front を照合する。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_dac",
        [
            "sys/dev/video/trident/present.c",
            "sys/dev/video/trident/regs.c",
            "sys/dev/video/trident/video.c",
            "tests/support/fixtures/gfx2/trident_device_fake.c",
            "tests/support/fixtures/gfx2/trident_sync_fake.c",
        ],
        {
            1: "DAC setup",
            2: "partial reset logical key",
            3: "put key and front disagree",
            4: "5e DAC rollback now works; update the expectation",
        },
        gc_sections=True,
        cflags=("-Wl,-e,dac_start",),
    )
