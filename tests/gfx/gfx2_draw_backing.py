"""Observe HAL DRAW allocation and submission with a modeled VRAM provider."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_cases, settle

HAL = ("session fence lock check_op surface enum display session_palette draw_bind layer_head layer_present cursor_blend draw_dirty owner_release "
       "modeset v1_bridge palette_state submit transfer_rows extended_2d masked_rop composite plan_actual extended overlay video_snapshot video_caps video_ext video_plan video_upload video_blit video_sample window_copy sysmem "
       "a0_weak format vram_heap sw_table sw_alpha sw_ckey sw_copy sw_fill sw_hostdata "
       "sw_line sw_mono sw_readback sw_rop sw_rop4 sw_stretch").split()
UNITS = [*(f"sys/hal/gfx/v2/{p}.c" for p in HAL),
         "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
         "lib/divdi3.c", "sys/kern/exec/appslot.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c"]


def verify(config):
    flags = ["-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=", "-fdata-sections",
             "-Itests/support/fixtures/input_policy"]
    result, = run_cases("gfx2_draw_backing", [(UNITS, flags, [])], gc_sections=True)
    settle(result, {1: "DRAW backing"})


if __name__ == "__main__":
    main(lambda config: None, verify)
