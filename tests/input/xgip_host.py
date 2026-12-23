import json
import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "tools"))
from tools.mkmod import pair_crc
from tools.module_schema import HEADER_FIELDS

OUT = Path("build/out")
TABLE = OUT / "usb/sys/dev/usb/usb_class.o"


def build(config):
    make(str(OUT / "usb.mod"), str(OUT / "r1/usb.mod"))


def pad_imports():
    meta = json.loads((OUT / "usb/usb_imports.json").read_text())
    expected = {
        "input_src_register": "int input_src_register(u8 kind, u8 origin, u16 *generation);",
        "input_src_release": "void input_src_release(u8 src, u16 generation);",
        "in2_pad_attach": "int in2_pad_attach(u8 dev, const IN2_PadCaps *caps, "
                          "void (*rumble)(void *ctx, u16 l, u16 r), void *ctx);",
        "in2_pad_report_native": "void in2_pad_report_native(int slot, const IN2_Gamepad *g);",
        "in2_pad_detach": "void in2_pad_detach(int slot);",
    }
    imports = meta["imports"]
    if len(imports) < 27:
        raise Failure("USB pad imports")
    for name, item in zip(expected, imports[22:27]):
        if (item["symbol"] != name or item["signature"] != expected[name] or
                not item["irq"] or item["context"] != "normal"):
            raise Failure("USB pad imports")
    return meta


def pairs(meta):
    for directory in (OUT, OUT / "r1"):
        image = (directory / "usb.mod").read_bytes()
        header = dict(zip(HEADER_FIELDS, struct.unpack_from("<36I", image)))
        if (header["ID"] != 14 or header["ABI"] != meta["module_abi_gen"] or
                header["IMPORT_COUNT"] != len(meta["imports"]) or header["IMAGE_SIZE"] != len(image) or
                header["PAIR_CRC"] != pair_crc((directory / "vmkernel.lz4").read_bytes())):
            raise Failure("USB kernel pair")


def verify(config):
    make(str(TABLE), str(OUT / "usb/usb_imports.json"))
    meta = pad_imports()
    cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
    fixture = Path("tests/support/fixtures/input_policy")
    with tempfile.TemporaryDirectory() as tmp:
        common = [cc, "-ffreestanding", "-fno-builtin", "-nostdlib", "-static",
                  "-D__cdecl=", "-ffunction-sections", "-Wl,--gc-sections",
                  "-I.", "-Isys/include", "-Isys/kern", "-Isdk/include/os32",
                  "sys/kern/kstring_c.c", fixture / "entry.S", TABLE]
        usb = Path("sys/dev/usb")
        enumeration = ["-I" + str(fixture), "-Isys/arch/x86", "sys/hal/input/pad2_core.c",
                       usb / "usb_enum.c", usb / "usb_cfgparse.c", usb / "usb_xfer.c",
                       usb / "usb_detach.c", usb / "ohci_done.c", usb / "xgip_pad.c"]
        for name, extra in [("xgip", ["-Isys/arch/x86", "sys/platform/pc98/usb_module.c"]), ("xusb", enumeration),
                            ("usb_clock", ["-Isys/arch/x86", usb / "usb_service.c", usb / "usb_xfer.c"])]:
            exe = Path(tmp) / name
            subprocess.run([*common, fixture / (name + ".c"), *extra, "-o", exe], check=True)
            run = subprocess.run(["qemu-i386", exe], timeout=10)
            if run.returncode:
                raise Failure(f"{name} assertion {run.returncode} failed")

    build(config)
    pairs(meta)


if __name__ == "__main__":
    main(build, verify)
