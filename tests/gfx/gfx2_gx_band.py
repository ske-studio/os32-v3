"""Compare SDK fallback with visible HAL software operations."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gx_queue import verify_sdk
from tests.support.media import main

ERRORS = {1: "open SDK surfaces", 2: "four REUSE probes", 3: "keyed COPY runs",
          4: "filtered STRETCH samples", 5: "ALPHA old pixels", 6: "LINE clipping",
          7: "overlap snapshot", 8: "horizontal split", 9: "allocation refusal",
          10: "raw range preflight", 11: "transparent MONO", 12: "edge refusal",
          13: "horizontal keyed split"}

if __name__ == "__main__":
    main(lambda config: None, lambda config: verify_sdk(config, "gfx2_gx_band", ERRORS))
