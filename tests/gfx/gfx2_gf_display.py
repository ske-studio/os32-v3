"""Public GeForce RAM DRAW with a modeled home framebuffer."""
from pathlib import Path
import sys
import re
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import main, run_cases, settle

HAL = ("edid_range session fence lock check_op surface enum display session_palette draw_bind layer_head layer_present cursor_blend draw_dirty owner_release "
       "modeset v1_bridge palette_state submit transfer_rows extended_2d masked_rop composite plan_actual extended overlay video_snapshot video_caps video_ext video_plan video_upload video_blit video_sample window_copy sysmem "
       "a0_weak format vram_heap sw_table sw_alpha sw_ckey sw_copy sw_fill sw_hostdata "
       "sw_line sw_mono sw_readback sw_rop sw_rop4 sw_stretch").split()
GF = ("layer_cursor display/cursor gf_draw_bind gf_draw_transfer gf_v2_preflight gf_v2_tables gf_v2_display gf_v2_enum gf_v2_fence gf_v2_life gf_v2_ops gf_v2_alloc gf_v2_gart instmem backend_geforce "
      "accel_surface accel_transfer accel_copy accel_fill accel_mono accel_m2mf accel_ifc "
      "accel_scale accel_rop accel_rop3 vram_view").split()
UNITS = [*(f"sys/hal/gfx/v2/{p}.c" for p in HAL), *(f"sys/dev/video/geforce/{p}.c" for p in GF),
         "sys/hal/gfx/gfx_present.c", "sys/hal/gfx/gfx_dirty.c", "sys/hal/gfx/gfx_scroll.c",
         "lib/divdi3.c", "sys/kern/exec/appslot.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c"]

def table_fields(source, start, fields):
    # Compile only the published slots under test. The other slots pull in
    # the firmware, recovery, IRQ and service startup code.
    body = (Path("sys/dev/video/geforce") / source).read_text().split(start, 1)[1].split("};", 1)[0]
    return "".join(re.findall(r"\.(?:" + "|".join(fields) + r")\s*=\s*&?\w+\s*,", body))


def verify(config):
    with tempfile.TemporaryDirectory() as directory:
        backend = table_fields("backend_geforce.c", "GfxBackend geforce_backend_ops = {",
                               ("layers", "native_ops", "native_provider", "native_release", "v2"))
        display = table_fields("display/links.c", "display_ops=(struct gf4_test_ops){",
                               ("set_mode", "dpms_set", "cursor_show"))
        (Path(directory) / "published.h").write_text(
            "static const GfxBackend published = {" + backend + "};\n"
            "static const struct gf4_test_ops scan_ops = {.ctx=&display,.ddc_read=read_ddc," + display + "};\n")
        verify_display(directory)


def verify_display(directory):
    flags = ["-I" + directory, "-DGF_PRODUCTION_MODULE", "-DMODE_LAYERS", "-Wl,--wrap=layer_reeval", "-DCASE=2", "-DOF_FIXTURE=0", "-Wl,--wrap=layer_head_new,--wrap=gfx2_dirty_alloc", "-D__cdecl=", "-DOS32_GEFORCE_MODULE",
             "-Wl,--wrap=pgalloc_alloc_n_owner,--wrap=pgalloc_free_n_owner",
             "-fdata-sections", "-Itests/support/fixtures/input_policy"]
    units = [*UNITS, "sys/dev/video/geforce/gf_load_state.c", "sys/hal/gfx/v2/cursor_layer.c",
             *(f"sys/dev/video/geforce/display/{unit}.c"
               for unit in ("dpms", "transaction", "output", "tmds", "modeset", "format", "fifo", "timing", "modes"))]
    cases = [(units, flags, [f"-DRECOVERY={case}"]) for case in [*range(12), 13]]
    for result in run_cases("gfx2_gf_display", cases, gc_sections=True):
        settle(result, {1: "GF display"})


if __name__ == "__main__":
    main(lambda config: None, verify)
