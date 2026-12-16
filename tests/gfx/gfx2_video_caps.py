"""gfx2_ext_caps video capabilities through the registered GeForce module table."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_route import FLAGS, UNITS
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    sources = [*UNITS, "sys/dev/video/geforce/geforce_body.c"]
    flags = [*FLAGS, "-DGF_ROUTE_TEST", "-DOS32_GEFORCE_MODULE"]
    cases = [(sources, flags, [f"-DPCI_ID={pci}"]) for pci in ("0x022110de", "0x022210de", "0")]
    for result in run_cases("gfx2_video_caps", cases, gc_sections=True):
        settle(result, {1: "module init", 2: "adapter registration", 3: "unexpected hardware",
                        4: "module video table", 5: "module PCI ID", 6: "video detail",
                        7: "video aggregate", 8: "invalid video output", 9: "no video table",
                        10: "video execution"})


if __name__ == "__main__":
    main(lambda config: None, verify)
