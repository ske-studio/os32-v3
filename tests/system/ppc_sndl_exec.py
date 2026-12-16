"""PPC32 sound admission, shared originals and private data across shell exec."""
from pathlib import Path
import os
import select
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.system.ppc_sndl_image import BASE, H, LIB, OUT, PAGE, require
from tests.support.media import PPC_MAKE, main, make, ppc_output
from tests.support.ppc_hdd_install import PROMPT, disk_drive, exit_status, guest, observe
from tests.support.ppc_sndl_probe import Ledger, initial_values, injected
from tests.support.ppc_sndl_root import sound_disk

FIX = Path("tests/support/fixtures/ppc_sndl")
PROBE = OUT / "sndprobe"


def build(config):
    product = ppc_output(config)
    make(*PPC_MAKE, "IMAGE=" + config, "-f", "Makefile", "-f", str(FIX / "app.mk"),
         str(product / "hdd/LOADER.ELF"), str(product / "hdd/PRODUCT.ELF"),
         str(product / "root-manifest.json"), str(LIB.with_suffix(".shlib")),
         *(str(PROBE / (name + ext)) for name in ("sound", "plain", "gui") for ext in (".elf", ".raw")))


def admission():
    exe = PROBE / "layout"
    subprocess.run(["gcc", "-m32", "-static", "-nostdlib", "-fno-pie", "-ffreestanding",
                    "-Isys/kern/exec", "-Isys/arch/ppc", "-Isdk/include/os32", "-Isys/include",
                    FIX / "layout.c", "sys/kern/exec/os32x_hdr.c", "-o", exe], check=True)
    result = subprocess.run(["qemu-i386", exe], timeout=10)
    require(result.returncode == 0, f"sound layout case {result.returncode}")
    for name in ("sound", "plain", "gui"):
        app = PROBE / (name + ".bin")
        result = subprocess.run([sys.executable, "sdk/mkos32x.py", app.with_suffix(".raw"), app,
                                 "--elf", app.with_suffix(".elf"), "--target", "ppc-powermac",
                                 "--cui-only"], capture_output=True, text=True)
        if name == "gui":
            require(result.returncode == 1 and "unsupported sound dependency" in
                    result.stdout + result.stderr, "sound GUI packaging")
            continue
        require(result.returncode == 0, "sound packaging " + result.stdout + result.stderr)
        header = struct.unpack_from("<16I", app.read_bytes())
        flags = H.OS32X_FLAG_PPC32 | H.OS32X_FLAG_CUI_ONLY
        if name == "sound":
            flags |= H.OS32X_FLAG_RING3 | H.OS32X_FLAG_SND
        require(header[3] == flags and header[10] == H.OS32X_APP_LOAD_ADDR and
                header[14] == (H.OS32_SHLIB_PROTOCOL if name == "sound" else 0), "sound flags")


class DebugPipe:
    def __init__(self, path):
        self.input = os.open(str(path) + ".out", os.O_RDWR)
        self.output = os.open(str(path) + ".in", os.O_RDWR)

    def read(self, count):
        data = b""
        while len(data) < count:
            if not select.select([self.input], [], [], 5)[0]:
                raise TimeoutError("GDB pipe")
            data += os.read(self.input, count - len(data))
        return data

    def write(self, data):
        os.write(self.output, data)

    def close(self):
        os.close(self.input)
        os.close(self.output)


def packet(stream, command):
    data = command.encode()
    stream.write(b"$" + data + b"#%02x" % (sum(data) & 255))
    require(stream.read(1) == b"+", "GDB acknowledgement")
    return response(stream)


def response(stream):
    require(stream.read(1) == b"$", "GDB response")
    reply = bytearray()
    while (byte := stream.read(1)) != b"#":
        require(byte, "GDB closed")
        reply.extend(byte)
    require(int(stream.read(2), 16) == sum(reply) & 255, "GDB checksum")
    stream.write(b"+")
    return reply.decode()


def inspect_pages(stream, kernel, app, library, plain):
    def words(addr, count=1):
        data = packet(stream, f"m{addr:x},{4*count:x}")
        return struct.unpack(f">{count}I", bytes.fromhex(data))

    def word(addr):
        return words(addr)[0]

    require(packet(stream, "Qqemu.PhyMemMode:1") == "OK", "physical GDB")
    # ppc_root_current loads the local root word with lis @ha / lwz @l.
    hi, lo = words(kernel["ppc_root_current"], 2)
    root = word(((hi & 65535) << 16) + (lo & 32767) - (lo & 32768))
    pt = word(root + (BASE >> 22) * 4) & -PAGE

    def pte(va):
        return word(pt + ((va >> 12) & 1023) * 4)

    private, text = struct.unpack_from(">2I", library, 80)
    entries = words(pt + ((BASE >> 12) & 1023) * 4, text + private)
    frames = words(kernel["sound_frames"], len(entries))
    require(all(frames), "missing originals")
    if plain:
        require(not any(e & 1 for e in entries), "plain sound mapping")
    else:
        for i, entry in enumerate(entries):
            require(entry & 7 == (5 if i < text else 7), "sound permissions")
            require(((entry & -PAGE) == frames[i]) == (i < text), "sound backing")
        initial_values(lambda va: word((pte(va) & -PAGE) + va % PAGE), private, text)
    gate = app["resume_probe"]
    addr = (pte(gate) & -PAGE) + gate % PAGE
    require(packet(stream, f"M{addr:x},4:00000001") == "OK", "resume probe")
    return frames


def exercise(product, directory, image, failure=None):
    disk = sound_disk(product, directory, image, PROBE / "sound.bin", PROBE / "plain.bin")
    library = image.read_bytes()
    kernel = H.Elf32(directory / "PRODUCT.ELF").symbols
    deadline = time.monotonic() + 100
    path = directory / "gdb"
    for suffix in (".in", ".out"):
        os.mkfifo(str(path) + suffix)
    devices = [*disk_drive(disk), "-nic", "none", "-usb", "-device", "usb-kbd",
               "-chardev", f"pipe,id=debug,path={path}", "-gdb", "chardev:debug"]
    with guest(None, "7450", directory, devices=devices, deadline=deadline,
               boot_device=r"hd:2,\LOADER.ELF", elf=directory / "PRODUCT.ELF") as vm:
        vm.wait(lambda s: None if "Loading /sys/shell.bin" in s else "HDD shell")
        while not vm.word("terminal", 20, deadline):
            time.sleep(.1)
        observe(vm, "prompt", lambda s: s.endswith(PROMPT))
        original = None
        ledger = Ledger(vm, deadline, library)
        lines = ("sndl_test", "sndl_test") if failure else (
            "exec /sys/lib/libos32snd.shlib", "sndl_test", "sndl_test", "plain")
        for n, line in enumerate(lines):
            if line == "sndl_test":
                # Complete the installed name without assuming a US underscore key.
                vm.keys("sndl", deadline)
                vm.key("tab", (), deadline)
                vm.key("backspace", (), deadline)
            else:
                vm.keys(line, deadline)
            echo = PROMPT + " " + line
            observe(vm, f"input{n}", lambda s: s.endswith(echo))
            vm.keys("\n", deadline)
            if not n and not failure:
                display = observe(vm, "reject", lambda s: echo + "\n" in s and s.endswith(PROMPT))
                require("exec: invalid executable" in display, "direct sound exec " + display[-240:])
                continue
            display = observe(vm, f"run{n}", lambda s: echo + "\n" in s and
                              (s.endswith("probe ready") or s.endswith(PROMPT)))
            if not n and failure:
                require(display.endswith(PROMPT), "injected exec succeeded")
                original = ledger.returned(failure)
                continue
            require(display.endswith("probe ready"), "probe launch " + display[-240:])
            app = H.Elf32(PROBE / ("plain.elf" if line == "plain" else "sound.elf"))
            ledger.active()
            stream = DebugPipe(path)
            try:
                vm.command("stop", deadline)
                # Screen captures also stop the CPU. Acknowledge any pending notifications.
                while select.select([stream.input], [], [], .05)[0]:
                    require(response(stream).startswith(("T", "S")), "GDB stop")
                require(packet(stream, "?").startswith(("T", "S")), "stopped guest")
                frames = inspect_pages(stream, kernel, app.symbols, library, line == "plain")
                require(original is None or original == frames, "original reuse")
                original = frames
                vm.command("cont", deadline)
            finally:
                stream.close()
            display = observe(vm, f"exit{n}", lambda s: s.endswith(PROMPT))
            require(ledger.returned() == original, "original retention")
            require("probe done" in display.rsplit(echo, 1)[1], "stub call")
            exit_status(vm, None, 0)


def verify(config):
    admission()
    with tempfile.TemporaryDirectory(dir=".") as tmp:
        directory = Path(tmp)
        real = LIB.with_suffix(".shlib")
        extra = bytearray(real.read_bytes())
        # Extend only the zero-filled tail and its page count.
        for fmt, offset, delta in (("<I", 24, 2 * PAGE), (">I", 80, 2)):
            struct.pack_into(fmt, extra, offset, struct.unpack_from(fmt, extra, offset)[0] + delta)
        fixture = directory / "extra.shlib"
        fixture.write_bytes(extra)
        for stage in ("private", "original"):
            product = injected(ppc_output(config), directory / (stage + "-kernel"), stage)
            exercise(product, directory / stage, fixture, stage)
        exercise(ppc_output(config), directory / "real", real)
        exercise(ppc_output(config), directory / "extra", fixture)


if __name__ == "__main__":
    main(build, verify)
