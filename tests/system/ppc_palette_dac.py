"""Compare the mac99 std VGA display with the RGB table supplied to gfx2."""
import os
from pathlib import Path
import struct
import subprocess
import sys
import time

from PIL import Image

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main
from tests.support.ppc_fixture import palette_media
from tests.support.ppc_vm import guest


def defaults(directory):
    # Emit RGB triples with Linux i386 write/exit, without a 32-bit libc.
    exe = directory / "colors"
    source = r'''
#include "lib/gfx2_pixel.h"
void _start(void) {
    u8 rgb[48];
    for (unsigned i = 0; i < 16; ++i) {
        u32 c = gfx2_px_default_color(i);
        rgb[3*i] = c >> 16; rgb[3*i+1] = c >> 8; rgb[3*i+2] = c;
    }
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(rgb), "d"(48) : "memory");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
'''
    subprocess.run(["gcc", "-m32", "-ffreestanding", "-fno-pie", "-nostdlib", "-static",
                    "-Isys/include", "-x", "c", "-", "-o", exe], input=source, text=True, check=True)
    return subprocess.check_output(["qemu-i386", exe])


def six(image):
    return image.point(lambda v: v >> 2)


def write_image(path, indexed, palette):
    pixels = indexed.tobytes()
    path.write_bytes(struct.pack(">HHH", *indexed.size, len(palette)//3) + palette +
                     bytes(i + 16 for i in pixels))
    indexed.putpalette(palette)
    return six(indexed.convert("RGB"))


def distinct(palette):
    fixed = [(v >> 5, (v >> 2) & 7, v & 3) for v in range(256)]
    fixed = [(r*255//7, g*255//7, b*85) for r, g, b in fixed]
    colors = set()
    for color in struct.iter_unpack("BBB", palette):
        nearest = min(fixed, key=lambda p: sum((a-b)**2 for a, b in zip(color, p)))
        rgb = tuple(v >> 2 for v in color)
        if rgb != tuple(v >> 2 for v in nearest):
            colors.add(rgb)
    return colors


def prepare(directory):
    bands = Image.frombytes("P", (640, 400), bytes(x//40 for x in range(640)) * 400)
    stripe = write_image(directory / "stripe", bands, defaults(directory))
    with Image.open(ROOT / "assets/pc98splash.png") as source:
        image = source.convert("RGB").resize((800, 500), Image.Resampling.LANCZOS)
    photo = image.quantize(240, Image.Quantize.MEDIANCUT, dither=Image.Dither.NONE)
    if len(photo.getcolors()) != 240:
        raise Failure("photo needs 240 colors")
    palette = bytes(photo.getpalette()[:720])
    colors = distinct(palette)
    if len(colors) < 64:
        raise Failure("too few non-CLUT colors")
    return stripe, write_image(directory / "photo", photo, palette), colors


def capture(vm, stage, deadline):
    path = vm.directory / (stage + ".ppm")
    vm.command("screendump", deadline, filename=str(path))
    with Image.open(path) as image:
        if image.size != (800, 600):
            raise Failure(f"{stage} geometry {image.size}")
        return six(image.convert("RGB"))


def shell(vm, stage, original=None):
    deadline = time.monotonic() + 30
    if original is not None:
        vm.key("esc", (), deadline)
    while time.monotonic() < deadline:
        if vm.word("terminal", 20, deadline):
            text = vm.screen(deadline).rstrip(" \n\0")
            if stage == "S0" and vm.word("rshell_active", 0, deadline):
                vm.key("esc", (), deadline)
            elif text.endswith("OS32:/$"):
                colors = set(capture(vm, stage, deadline).getdata())
                # 起動の文は黒地に文字の 8 色。戻った後は、始めと同じ色だけ。
                text = (0, 0, 0) in colors and len(colors) > 1 and all(v in (0, 63) for c in colors for v in c)
                if text if original is None else colors == original:
                    return colors
        vm.pump(.1)
    raise Failure(f"{stage} shell colors or prompt")


def show(vm, stage, name, expected, points):
    vm.keys(f"paldac /{name}\n", time.monotonic() + 10)
    deadline = time.monotonic() + 20
    while True:
        screen = capture(vm, stage, deadline)
        if all(screen.getpixel(p) == expected.getpixel(p) for p in points):
            return screen
        if time.monotonic() + .3 >= deadline:
            return screen
        vm.pump(.1)


def verify(config):
    directory = Path(os.environ["OS32_VERIFY_OUT"]).resolve() / "palette"
    directory.mkdir()
    stripe, photo, colors = prepare(directory)
    observe(palette_media(directory), stripe, photo, colors)


def observe(iso, stripe, photo, colors):
    evidence = Path("evidence/7450/palette").resolve()
    with guest(iso, "7450", evidence, devices=["-nic", "none", "-usb", "-device", "usb-kbd"],
               deadline=time.monotonic() + 150) as vm:
        vm.wait(lambda s: None if "Loading /sys/shell.bin" in s else "PowerMac shell")
        original = shell(vm, "S0")
        samples = [(x, y) for x in range(20, 640, 40) for y in (0, 200, 399)]
        bands = show(vm, "S1", "stripe", stripe, samples)
        shell(vm, "S2", original)
        points = [(400, 250), (max(range(800), key=lambda x: sum(photo.getpixel((x, 499)))), 499)]
        screen = show(vm, "S3", "photo", photo, points)
        actual = screen.crop((0, 0, *photo.size))
        matches = sum(a == b for a, b in zip(actual.getdata(), photo.getdata()))
        count = len(colors.intersection(actual.getdata()))
        print(f"photo matches={matches}/400000 distinct={count}")
        if matches < 396000 or count < 64:
            raise Failure("photo mismatch")
        if any(bands.getpixel(p) != stripe.getpixel(p) for p in samples):
            raise Failure("stripe mismatch")
        shell(vm, "S4-before", original)
        if show(vm, "S4", "photo", photo, points).tobytes() != screen.tobytes():
            raise Failure("photo re-entry mismatch")
        shell(vm, "S4-after", original)


if __name__ == "__main__":
    main(lambda config: None, verify)
