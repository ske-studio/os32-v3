"""期待の出所: PPC_FB_BAND_DESIGN (設計) §6 と確定節。"""
import os
from pathlib import Path
import re
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.gfx2_host import _compiler
from tests.support.media import Failure, PPC_MAKE, main, make
from tests.support.ppc_vm import guest

PM = Path("sys/platform/powermac")
BUILD = [*PPC_MAKE, "IMAGE=powermac"]
UNITS = ("display_provider", "console_text", "usb_platform", "ppc_kernel")

# Exercise the machine expressions with the flags recorded by the normal build.
# Only the firmware, device address and sync instruction are supplied here.
PROBE = r'''
#include "rh_observe.h"
#include "ofw.h"
#include "kstring.h"
#include "tests/support/fixtures/fm_control/check.h"
static u8 screen[80][640] __attribute__((aligned(4096)));
void ppc_sync(void) {}
int ofw_finddevice(const char *p) { return 1; }
int ofw_call(const char *s, unsigned n, unsigned m, cell *a) { a[1] = 2; return 0; }
int ofw_call_method(const char *s, int h, unsigned n, unsigned m, cell *a)
{ a[2] = 1; return 0; } /* identity translation */
int ofw_getprop(int h, const char *s, void *p, unsigned cap)
{
    if (!kstrcmp(s, "device_type")) { kmemcpy(p, "display", 8); return 8; }
    u32 v = !kstrcmp(s, "address") ? (u32)screen : !kstrcmp(s, "width") ? 640 :
        !kstrcmp(s, "linebytes") ? 640 : !kstrcmp(s, "height") ? 80 :
        !kstrcmp(s, "depth") ? 8 : !kstrcmp(s, "mmu") ? 1 : 0;
    if (!v) return -1;
    for (int i = 0; i < 4; i++) ((u8 *)p)[i] = v >> (24 - 8*i);
    return 4;
}
@usb@
void _start(void)
{
    check(pm_rh_capture(1) == 1, "OF capture");
    const struct pm_rh_fb *fb = pm_rh_framebuffer();
    check(fb->bytes == 640*64, "capture height");
    struct { u32 fb_va; } device = {(u32)screen}, *dev = &device;
    kmemset(screen, 0xab, sizeof(screen));
    u32 bound = @bind@;
    pm_rh_bind(bound);
    check(bound == (EXPECT ? dev->fb_va : 0), "bind address");
    pm_rh_stage(1);
    check(screen[0][640/18+8] == (EXPECT ? 255 : 0xab), "stage ink");
    for (unsigned i = EXPECT ? 32 : 0; i < 80; i++)
        for (unsigned x = 0; x < 640; x++)
            check(screen[i][x] == (EXPECT && i < 64 ? 0 : 0xab), "stage extent");
    pm_rh_phy(1, 2, 3, 4);
    check(screen[30][2] == (EXPECT ? 255 : 0xab), "PHY ink");
    for (unsigned i = EXPECT; i < 80; i++)
        for (unsigned x = 0; x < 640; x++) check(screen[i][x] == 0xab, "PHY extent");
    @top@
    check((@rows@) == EXPECT, "provider rows");
    check((@attach@) == EXPECT, "console top");
    int y[] = {-1,0,15,16,63,64,79,80}, cx, cy;
    int plain[] = {-1,0,0,1,3,4,4,5}, band[] = {-1,-1,-1,-1,-1,0,0,1};
    for (int i = 0; i < 8; i++) {
        usb_mouse_text_cell(16, y[i], &cx, &cy);
        check(cx == 2 && cy == (EXPECT ? band : plain)[i], "USB cell");
    }
    passed();
}
'''


def host(out):
    source = PROBE
    for key, unit, pattern in (
            ("usb", "usb_platform", r"(static void usb_mouse_text_cell\b.*?\n})"),
            ("bind", "ppc_kernel", r"pm_rh_bind\((.*?)\);"),
            ("top", "display_provider", r"(const u32 top\s*=.*?;)"),
            ("rows", "display_provider", r"\.protected_rows\s*=\s*([^,}]+)"),
            ("attach", "console_text", r"pm_console_attach\([^,]+,[^,]+,(.*?)\);")):
        value, = re.findall(pattern, (PM / (unit + ".c")).read_text(), re.S)
        source = source.replace(f"@{key}@", value)
    probe = out / "probe.c"
    probe.write_text(source)
    objects = [out / PM / (unit + ".o") for unit in UNITS]
    previous = {}
    for band, debug, expect in ((0, 1, 0), (1, 1, 64), (0, 1, 0), (1, 0, 0)):
        make(*BUILD, f"KB_OUT={out}", f"PPC_RH_BAND={band}", f"FEATURE_KDEBUG={debug}", *objects)
        for obj in objects:
            stamp = obj.stat().st_mtime_ns
            if stamp <= previous.get(obj, 0):
                raise Failure(f"stale {obj.name}")
            previous[obj] = stamp
        flags = (out / "config/source-date.flags").read_text().split()
        exe = out / "probe"
        subprocess.run([*_compiler(True), *(f for f in flags if f.startswith(("-D", "-I"))),
                        f"-DEXPECT={expect}", probe, PM / "rh_observe.c", "sys/kern/kstring_c.c",
                        "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True, timeout=15)
        print(f"rebuilt four objects band={band} debug={debug} top={expect}")


def observe(out, band):
    from PIL import Image

    top = 64 if band else 0
    folder = Path("evidence/7400") / ("band" if band else "product")
    deadline = time.monotonic() + 150
    prompt = "OS32:/$"
    with guest(out / "boot.iso", "7400", folder, machine="mac99,via=pmu",
               devices=["-nic", "none", "-usb", "-device", "usb-kbd"], deadline=deadline) as vm:
        vm.wait(lambda text: None if "Loading /sys/shell.bin" in text else "resident shell")

        def capture():
            lines = vm.screen(deadline).split("\n")
            return [line.rstrip(" \0") for line in lines]

        while not "\n".join(capture()).rstrip().endswith(prompt) or vm.word("rshell_active", 0, deadline):
            if vm.word("rshell_active", 0, deadline):
                vm.key("esc", (), deadline)
            time.sleep(.2)
        vm.keys("clear\n", deadline)
        while True:
            lines = capture()
            if lines[0] == prompt and not any(lines[1:]):
                break
            time.sleep(.1)
        for suffix in ("cells", "ppm"):
            (folder / f"screen.{suffix}").rename(folder / f"clear.{suffix}")
        with Image.open(folder / "clear.ppm") as image:
            # Shinonome 16 ANK 'O' at column zero, independent of the terminal's top.
            mask = bytes.fromhex("00384444828282828282824444380000")
            bg, fg = image.getpixel((0, top)), image.getpixel((2, top+1))
            if (image.size != (800, 600) or len(lines) != (33 if band else 37) or bg == fg or
                    any(image.getpixel((x, top+y)) != (fg if bits & (128 >> x) else bg)
                        for y, bits in enumerate(mask) for x in range(8))):
                raise Failure("prompt position")
            strip = image.crop((0, 0, 800, 64))
            if band and strip.getpixel((800//18+8, 0)) == strip.getpixel((0, 0)):
                raise Failure("missing stage 1")
            first = image.crop((0, top, 800, top+16))
        vm.keys("echo band\n", deadline)
        while capture()[1:3] != ["band", prompt]:
            time.sleep(.1)
        with Image.open(folder / "screen.ppm") as image:
            if first == image.crop((0, top, 800, top+16)):
                raise Failure("first row unchanged")
            if band and strip != image.crop((0, 0, 800, 64)):
                raise Failure("stage overwritten")
        vm.keys("\n" * len(lines), deadline)
        while any(line != prompt for line in capture()):
            time.sleep(.1)


def verify(config):
    out = Path(os.environ["OS32_VERIFY_OUT"])
    if config == "host":
        return host(out)
    for band in (0, 1):
        make(*BUILD, f"KB_OUT={out}", f"PPC_RH_BAND={band}", "FEATURE_KDEBUG=1", "all", "private-iso")
        observe(out, band)


if __name__ == "__main__":
    main(lambda config: None, verify)
