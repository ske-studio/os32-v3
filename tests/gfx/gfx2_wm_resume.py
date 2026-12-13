"""Observe WM restore, rebind and WAIT through the production wire handler."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_wm_bind import verify
from tests.gfx.gfx2_wm_propose import idle_cycle
from tests.support.media import main


if __name__ == "__main__":
    main(lambda config: None, lambda config: verify(config, "wm_resume", idle_cycle))
