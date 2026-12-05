"""rebind の解除失敗後に staging のページと転送回数を照合し、本人の再解除を試す。"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import host_check


if __name__ == "__main__":
    host_check(
        "gfx2_layer_revoke",
        [
            "sys/hal/gfx/v2/v1_bridge.c",
            "sys/hal/gfx/v2/surface.c",
            "sys/hal/gfx/v2/lock.c",
            "sys/hal/gfx/v2/owner_release.c",
        ],
        {
            1: "locked alias setup",
            2: "failed mapping retained",
            3: "revoke-only unlock",
            4: "5b revoke now works; update the expectation and mutate ordinary lookup priority",
        },
        gc_sections=True,
        cflags=("-Wl,-e,revoke_start",),
    )
