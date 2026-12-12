"""D3 §5 F-1a and F-1b, public band transfers on both CPUs and the PC-98 GF provider."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.gfx.gfx2_gf_display import UNITS
from tests.support.gfx2_ext2d import verify_ext
from tests.support.gfx2_host import main, run_cases, settle


def verify(config):
    verify_ext(config, "gfx2_transfer_edges",
               {2: "band shape and samples", 3: "transfer direction", 4: "edge waits",
                5: "band reservation and snapshot", 6: "sparse rows and failure",
                7: "planar DRAW overlap", 8: "unique READBACK shape",
                9: "DRAW stretch preflight and GET"})
    if config == "pc98":
        flags = ["-DRECOVERY=0", "-DCASE=2", "-DREGISTERED=0", "-DOF_FIXTURE=0",
                 "-D__cdecl=", "-DOS32_GEFORCE_MODULE", "-fdata-sections",
                 "-Itests/support/fixtures/input_policy", "-Wl,-e,edges_start",
                 "-Wl,--wrap=gf2_emit,--wrap=gf2_kick,--wrap=gf2_fence_poll",
                 "-Wl,--wrap=gf3_fill_emit,--wrap=gf3_copy_emit",
                 "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner",
                 "-Wl,--wrap=kmalloc,--wrap=kfree"]
        result, = run_cases("gfx2_transfer_gf", [(UNITS, flags, [])], gc_sections=True)
        settle(result, {1: "GF band transfers"})


if __name__ == "__main__":
    main(lambda config: None, verify)
