"""Observe WM restore, rebind and WAIT through the production wire handler."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_wm_bind import verify
from tests.gfx.gfx2_wm_propose import idle_cycle
from tests.support.media import main


def prepare(src):
    idle_cycle(src)
    # Host substitutes for the executable header and kernel DRAW acquisition.
    for name, signature, result in [
        ("os32x", "pub fn classify_path(path: &[u8]) -> Kind", "Kind::FullScreen"),
        ("gx", "pub fn rebind() -> i32", "0"),
    ]:
        path = src / f"{name}.rs"
        text = path.read_text()
        start = text.index(signature)
        end = text.index("\n}", start) + 2
        path.write_text(text[:start] + signature + " { " + result + " }" + text[end:])


if __name__ == "__main__":
    main(lambda config: None, lambda config: verify(config, "wm_resume", prepare))
