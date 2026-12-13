"""Compare SDK fallback with visible HAL software operations."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gx_queue import SOURCES, verify_sdk
from tests.support.media import main

ERRORS = {1: "open SDK surfaces", 2: "four REUSE probes", 3: "keyed COPY runs",
          4: "filtered STRETCH samples", 5: "ALPHA old pixels", 6: "LINE clipping",
          7: "overlap snapshot", 8: "horizontal split", 9: "allocation refusal",
          10: "raw range preflight", 11: "transparent MONO", 12: "edge refusal",
          13: "horizontal keyed split", 14: "reverse PUT width preflight",
          15: "diagonal LINE steps", 16: "completed fence reuse",
          17: "scaled transfer geometry", 18: "composite rules", 19: "masked operations",
          20: "extension preflight",
          21: "wide STRETCH", 22: "wide ALPHA", 23: "wide LINE", 24: "wide MONO",
          25: "empty and invalid geometry", 26: "clipped queue",
          27: "wide product coordinate", 28: "wide fraction coordinate",
          29: "wide boundary", 30: "wide GET probe", 31: "wide samples",
          32: "wide MONO phase", 33: "LINE delta limit",
          34: "four-plane INDEX8 raw COPY key"}

# The fixture includes band.c to count the SDK raster steps.
BAND_SOURCES = [src for src in SOURCES if src != "userland/lib/gfx/v2/band.c"]

BAND_SOURCES.extend(["userland/lib/gfx/v2/extended.c", "-Wl,--wrap=gx_ext_fallback"])

def reference(dst, filtered, alternating):
    positions, pixels = [], []
    blue = [255 * (x % 2) if alternating else x % 256 for x in range(4096)]
    for i in range(dst - 100, dst):
        v = (2 * i + 1) * 4096 * 32768 // dst - 32768 * filtered
        positions.append(v)
        x = v >> 16
        weight = (v >> 8) & 255 if filtered else 0
        pixels.append((blue[x] * (256 - weight) + blue[min(x + 1, 4095)] * weight + 128) >> 8)
    start = positions[0] >> 16
    end = min(4096, (positions[-1] >> 16) + 1 + filtered)
    return [dst, filtered, start, end - start, *positions, *pixels]


def verify(config):
    cases = [reference(dst, filtered, alternating)
             for dst, filtered in ((1100000, 0), (70000, 1)) for alternating in (0, 1)]
    with tempfile.TemporaryDirectory() as tmp:
        table = Path(tmp) / "reference.c"
        rows = ",\n".join("{" + ",".join(map(str, row)) + "}" for row in cases)
        table.write_text("const unsigned wide_ref[4][204] = {" + rows + "};\n")
        verify_sdk(config, "gfx2_gx_band", ERRORS, [*BAND_SOURCES, table])


if __name__ == "__main__":
    main(lambda config: None, verify)
