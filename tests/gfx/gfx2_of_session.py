"""Exercise the PowerMac provider through public display and submission calls."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tests.support.gfx2_host import layer_sources
from tools.ops.kernel_includes import include_flags

SOURCES = [
    "tests/support/fixtures/gfx2/gfx2_of_session.c",
    "tests/support/fixtures/gfx2/gfx2_of_platform.c",
    "lib/divdi3.c", "sys/kern/exec/appslot.c", "sys/kern/kstring.c", "sys/kern/kstring_c.c",
    *[f"sys/hal/gfx/{name}.c" for name in ("gfx_present", "gfx_dirty", "gfx_scroll")],
    *[f"sys/hal/gfx/v2/{name}.c" for name in (
        "session", "surface", "enum", "display", "session_palette", "draw_bind", "layer_head", "layer_present", "overlay", "video_plan", "video_sample", "video_snapshot", "cursor_blend",
        "draw_dirty", "modeset", "v1_bridge", "lock", "palette_state", "submit", "transfer_rows", "extended", "video_ext", "video_blit", "video_upload", "video_caps", "extended_2d", "plan_actual", "format",
        "sw_fill", "sw_copy", "sw_mono", "sw_ckey", "sw_rop", "sw_readback", "sw_hostdata",
        "sw_table", "sw_line", "sw_stretch", "sw_alpha", "sw_rop4", "window_copy", "caps", "fence", "backend_reg", "vram_heap", "sysmem")],
    *[f"sys/dev/video/of_fb/{name}.c" for name in ("of_fb_v2", "backend_of_fb", "of_fb_draw")],
    *[f"sys/hal/gfx/sync/{name}.c" for name in ("sync_bind", "sync_gap", "sync_storage", "sync_write")],
    "sys/hal/gfx/provider.c",
]
FLAGS = ["-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding", "-fno-pie",
         "-no-pie", "-fno-stack-protector", "-nostdlib", "-static", "-ffunction-sections",
         "-fdata-sections", "-Wl,--gc-sections", "-D__cdecl=", "-include", "gfx_hal.h",
         "-include", "sys/platform/powermac/platform_display_fallback.h",
         "-Itests/support/fixtures/input_policy", "-Itests/support/fixtures/gfx2/of_host",
         "-Isys/platform/powermac", "-Isys/arch/ppc",
         "-Isys/arch/x86", "-Isys/arch/ppc/boot", "-DKBOOT_SH=1",
         "-include", "tests/support/fixtures/gfx2/of_io.h", "-I.", "-Isys/hal/gfx/v2", *include_flags(ROOT)]


def run_cases(cases, extra=()):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "session"
        backend = "sys/dev/video/of_fb/backend_of_fb.c"
        measured = Path(tmp) / "of_fb.o"
        subprocess.run(["gcc", *FLAGS, "-DKDEBUG_MEASURE", "-c", backend, "-o", measured],
                       cwd=ROOT, check=True)
        units = [measured if unit == backend else unit for unit in SOURCES]
        if any(flag.startswith("-DBIG_WIDTH") for flag in extra):
            units.extend(["sys/kern/console/gfx_console.c", "sys/kern/console/fbcon.c"])
        units.extend(f"userland/lib/gfx/v2/{name}.c" for name in ("context", "modekey", "exclusive", "surface"))
        units.append("sys/kern/gfx/osri/gfx_osri_view.c")
        units.append("sys/kern/gfx/osri/gfx_osri_boot.c")
        units.extend(["sys/kern/exec/shell_service.c", "sys/hal/gfx/v2/cursor_layer.c"])
        wrap = "-Wl,--wrap=layer_reeval,--wrap=layer_repaint_change,--wrap=display_provider_public_init_ok"
        wrap += ",--wrap=display_provider_raster_reset,--wrap=of_fb_unbind,--wrap=gfx_kernel_framebuffer"
        headers = Path(os.environ.get("CROSS_DIR", "/home/hight/opt/cross")) / "i386-elf/include"
        subprocess.run(["gcc", *FLAGS, "-DGX_SHLIB", "-isystem", str(headers),
                        "-DMODE_LAYERS", *extra, wrap, *layer_sources(units), "-o", exe], cwd=ROOT, check=True)
        failed = []
        for case in cases:
            result = subprocess.run(["qemu-i386", exe, case], timeout=30)
            print(f"case {case}: exit {result.returncode}", flush=True)
            if result.returncode:
                failed.append(case)
        if failed:
            raise SystemExit("failed cases " + ", ".join(failed))


def verify(config):
    run_cases("ABCDEFGabcdefghijklmnopqrstuvwxyz", ["-DTEST_OF_SPLASH"])
    for width in (1920, 800):
        run_cases("TMe", ["-DTEST_OF_SPLASH", f"-DBIG_WIDTH={width}"])


if __name__ == "__main__":
    main(lambda config: None, verify)
