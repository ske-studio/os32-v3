"""gfx2_ext_caps video capabilities through the registered GeForce module table."""
from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_route import FLAGS, UNITS
from tests.support.gfx2_host import main, run_cases, run_host, settle


def verify(config):
    if config == "pc98":
        run_host("gf_diag", ["sys/dev/video/geforce/diag/gf_" + name + "_test.c"
                             for name in ("foundation", "command")],
                 {1: "GF1 early read", 2: "GF1 rejection", 3: "GF2 early read",
                  4: "GF2 rejection", 5: "GF1 stopped status", 6: "GF2 stopped status"},
                 gc_sections=True, cflags=["-D__cdecl="])
    with tempfile.TemporaryDirectory() as tmp:
        # Use the product setup and first access, leaving ROM execution to the device.
        devinit = Path("sys/dev/video/geforce/devinit.c").read_text()
        part = devinit[devinit.index("static int foundation_read"):devinit.index("static int foundation_result")]
        part += devinit[devinit.index("int gf_production_prepare"):devinit.index("static int read_rom")]
        Path(tmp, "first_access.inc").write_text(part)
        registration(tmp)


def registration(tmp):
    sources = [*UNITS, "sys/dev/video/geforce/geforce_body.c"]
    flags = [*FLAGS, f"-I{tmp}", "-DGF_ROUTE_TEST", "-DOS32_GEFORCE_MODULE"]
    cases = [(sources, flags, [f"-DPCI_ID={pci}"]) for pci in ("0x022110de", "0x022210de", "0")]
    for result in run_cases("gfx2_video_caps", cases, gc_sections=True):
        settle(result, {1: "module init", 2: "adapter registration", 3: "unexpected hardware",
                        4: "module video table", 5: "module PCI ID", 6: "video detail",
                        7: "video aggregate", 8: "invalid video output", 9: "no video table",
                        10: "video execution", 11: "GF load access", 12: "GF first access order"})


if __name__ == "__main__":
    main(lambda config: None, verify)
