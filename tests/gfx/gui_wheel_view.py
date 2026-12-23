from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import main


def verify(config):
    wheel = Path("sdk/rust/os32api/src/gui/wheel.rs").resolve()
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "view"
        probe = f'#[path = "{wheel}"] mod wheel;\n' + """
use wheel::view_top;

fn main() {
    assert_eq!(view_top(4, 2, 12, 5), 2, "positive lines moved down");
    assert_eq!(view_top(2, 3, 12, 5), 0, "view scrolled before start");
    assert_eq!(view_top(6, -3, 12, 5), 7, "view scrolled past end");
    assert_eq!(view_top(0, -1, 5, 5), 0, "exact fit moved");
    assert_eq!(view_top(0, -1, 3, 5), 0, "short view moved");
}
"""
        subprocess.run(["rustc", "--edition=2021", "-", "-o", exe],
                       input=probe, text=True, check=True)
        subprocess.run([exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
