"""Exercise the real Trident lifecycle with a modeled Ra266 host bridge."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_trident_draw import OPTIONS, UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        fixture = Path("tests/support/fixtures/gfx2")
        source = (fixture / "gfx2_trident_draw.c").read_text()
        helpers, setup = source.split("void _start(void)\n{")
        (Path(tmp) / "tri.inc").write_text(helpers)
        (Path(tmp) / "setup.inc").write_text(setup.split("    gfx_prepare_backend();\n    gfx_client_to_gshell();")[0])
        cases = [([*UNITS, "sys/dev/pci/pci_decode.c"],
                  [*OPTIONS, "-I"+tmp, "-I"+str(fixture), "-DBWCE_TEST"],
                  ["-DTRI_DIRECT=0", "-DTRI_PARENT_CASE=0"])]
        for result in run_cases("ra266_bwce", cases, gc_sections=True):
            settle(result, {51: "BWCE start", 52: "BWCE restore", 53: "BWCE identity",
                            54: "BWCE byte", 55: "BWCE active", 56: "BWCE failure",
                            57: "TVRAM restore"})


if __name__ == "__main__":
    main(lambda config: None, verify)
