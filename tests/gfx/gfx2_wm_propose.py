"""Exercise WM Configure delivery through the wire handler."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_wm_bind import verify
from tests.support.media import main


def idle_cycle(src):
    # WAIT runs one desktop cycle before checking readiness. No devices on host.
    wm = src / "wm.rs"
    signature = "pub fn wm_cycle(st: &mut GuiState, ctx: input::Ctx) {"
    text = wm.read_text()
    assert text.count(signature) == 1
    wm.write_text(text.replace(signature, signature + """
    let _ = (st, ctx);
}
#[allow(dead_code)]
fn desktop_cycle(st: &mut GuiState, ctx: input::Ctx) {"""))


if __name__ == "__main__":
    main(lambda config: None, lambda config: verify(config, "wm_propose", idle_cycle))
