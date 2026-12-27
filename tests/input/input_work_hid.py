"""Deliver descriptor-based reports and clocked repeats through each machine adapter."""
from pathlib import Path
import os
import subprocess
import sys
import shutil

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.host_compile import build_probe
from tests.support.media import Failure, main
from tests.support.product import flags


def verify(config, viewer=False, boot=False, occupied=False, registration=False, full=False):
    ppc = config != "pc98"
    prefix = "powerpc" if ppc else "i386"
    cc = Path(os.environ["PPC_CROSS_DIR" if ppc else "CROSS_DIR"]) / "bin" / (prefix + "-elf-gcc")
    fixture = Path("tests/support/fixtures/input_policy")
    variable = "KB_INC" if ppc else "INC_KERNEL"
    includes = subprocess.check_output(["make", "-s", "--no-print-directory", *flags(config),
        "--eval=work-includes: ; @echo $(" + variable + ")", "work-includes"], text=True).split()
    sources = ["sys/kern/kstring_c.c", "sys/kern/io_work.c", "sys/kern/io_policy.c", "sys/kern/idle_work.c"]
    defines = []
    if viewer:
        sources.extend([fixture / "osri_work.c", "sys/platform/pc98/boot_splash.c",
                        "sys/platform/pc98/video/legacy_display.c", "sys/platform/pc98/splash_image.c", "sys/platform/pc98/video/splash_raster_image.c"])
        sources.extend("sys/platform/pc98/video/splash_raster" + suffix + ".c"
                       for suffix in ("", "_play", "_plan", "_run"))
        defines.append("-Wl,--wrap=pc98_splash_raster_state,--wrap=pl_run_timing,--wrap=pl_v2_frame")
    else:
        sources.append(fixture / ("work_boot.c" if boot else "work.c"))
        if boot:
            sources.extend(["sys/kern/input_bridge.c", "sys/platform/powermac/usb_platform.c" if ppc else "sys/input/keymaps/pc98_jp.c"])
        hal = ["usb_input", "kbd_merge", "keymap_eval", "keymap_state", "keymap_registry",
               "legacy_keymap", "legacy_mode", "legacy_ring", "in2_dev"]
        # The boot-order probe also runs on the pre-6b source tree.
        if Path("sys/hal/input/input_work.c").exists():
            hal.append("input_work")
        sources.extend("sys/hal/input/" + name + ".c" for name in hal)
        sources.extend(["sys/dev/usb/hid_report.c", "sys/dev/usb/hid_kbd_map.c", "sys/input/keymaps/hid_jp.c",
                        "sys/input/input_policy.c", "sys/input/input_delivery.c", "sys/input/input_context.c", "sys/input/input_interrupt.c",
                        "sys/kern/io_kapi.c"])
        if not boot:
            sources.extend(["sys/kern/av_focus.c", "sys/hal/input/in2_excl.c", "sys/hal/input/in2_reclaim.c"])
        if occupied:
            defines.append("-DOCCUPIED")
        if full:
            defines.extend(["-DFULL", "-Wl,--wrap=io_register"])
        if registration:
            defines.append("-DCHECK_REGISTRATION")
    # Keep include and source names stable across independent runner copies.
    path = Path(".input-work-hid")
    path.mkdir()
    try:
        (path / "arch_io.h").write_text((fixture / "arch_io.h").read_text() +
            "\nstatic inline int _irq_enabled(void){return !input_test_irq;}\n"
            "static inline void _idle(void){}\n"
            "static inline void _enable(void){input_test_irq=0;}\n"
            "#ifdef __PPC__\nstatic inline unsigned ppc_irq_save(void){return irq_save();}\n"
            "static inline void ppc_irq_restore(unsigned f){irq_restore(f);}\n#endif\n")
        (path / "platform_io.h").write_text("static inline unsigned inp(unsigned port){return 0;}\n")
        if not ppc and not viewer and not boot:
            jump = path / "jump.o"
            subprocess.run(["nasm", "-f", "elf32", "sys/arch/x86/kernel/setjmp.asm", "-o", jump], check=True)
            inspector = path / "pending.c"
            inspector.write_text('#include "sys/hal/input/input_work.c"\n'
                'unsigned work_pending(void) { unsigned n=0; for(unsigned i=0;i<REPEAT_SLOTS;i++)'
                ' n+=slots[i].key.src!=0; return n; }\n')
            sources.remove("sys/hal/input/input_work.c")
            sources.extend(["sys/input/keymaps/pc98_jp.c", inspector, jump, fixture / "work_v86.c", "sys/platform/pc98/legacy/v86.c", "sys/platform/pc98/legacy/v86_pic.c"])
        if viewer:
            (path / "platform_io.h").write_text(
                '#include "memmap.h"\n'
                "unsigned osri_status(unsigned); void osri_out(unsigned,unsigned);\n"
                "static inline unsigned inp(unsigned port){return osri_status(port); }\n"
                "static inline void outp(unsigned port,unsigned value){osri_out(port,value); }\n")
        if not (viewer or boot or ppc):
            usb = Path("sys/dev/usb")
            exe = path / "hid"
            build_probe(cc, ["-Os", "-ffunction-sections", "-ffreestanding", "-nostdlib",
                "-static", "-Wl,--gc-sections", "-D__cdecl=", "-I" + str(path), "-I" + str(fixture),
                *includes, "-I."], [fixture / "entry.S", fixture / "hid_enum.c",
                *(usb / (name + ".c") for name in ("usb_enum", "usb_detach", "usb_cfgparse", "usb_class",
                    "usb_xfer", "ohci_done", "hid_report", "hid_kbd", "hid_mouse", "hid_kbd_map")),
                "sys/kern/kstring_c.c", "sys/input/keymaps/hid_jp.c", "sys/hal/input/usb_input.c", "sys/hal/input/legacy_mode.c",
                "sys/hal/input/mouse_ext.c"], exe, link_flags=["-lgcc"])
            result = subprocess.run(["qemu-i386", exe], timeout=10)
            if result.returncode:
                raise Failure(f"HID enumeration probe {result.returncode}")
        exe = path / "repeat"
        build_probe(cc, ["-Os", "-ffunction-sections", "-fdata-sections", "-ffreestanding",
            "-fno-builtin", "-nostdlib", "-static", "-Wl,--gc-sections", "-D__cdecl=",
            *(["-msdata=none", "-msoft-float"] if ppc else []), "-I" + str(path), "-I" + str(fixture),
            *includes, "-I.", *defines], [fixture / "entry.S", *sources], exe, link_flags=["-lgcc"])
        result = subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe])
        if result.returncode:
            name = "OSRI frame" if viewer else "USB repeat delivery"
            raise Failure(f"{name} probe {result.returncode}")
    finally:
        shutil.rmtree(path)


if __name__ == "__main__":
    main(lambda config: None, verify)
