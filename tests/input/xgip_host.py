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
TABLE = OUT / "usb/usb_class.o"
KHEAP = ["-Itests/support/fixtures/input_policy", "-Isys/arch/x86", "-Isys/platform/pc98", "-Isys/kern/mm", "-Isys/kern/irq", "-Isys/hal/time"]


def build(config):
    make(str(OUT / "xgip.mod"), str(OUT / "r1/xgip.mod"))


def pad_imports():
    meta = json.loads((OUT / "xgip/xgip_imports.json").read_text())
    expected = {
        "input_src_register": "int input_src_register(u8 kind, u8 origin, u16 *generation);",
        "input_src_release": "void input_src_release(u8 src, u16 generation);",
        "in2_pad_attach": "int in2_pad_attach(u8 dev, const IN2_PadCaps *caps, "
                          "void (*rumble)(void *ctx, u16 l, u16 r), void *ctx);",
        "in2_pad_report_native": "void in2_pad_report_native(int slot, const IN2_Gamepad *g);",
        "in2_pad_detach": "void in2_pad_detach(int slot);",
    }
    imports = {item["symbol"]: item for item in meta["imports"]}
    for name, signature in expected.items():
        item = imports.get(name)
        if (not item or item["signature"] != signature or
                not item["irq"] or item["context"] != "normal"):
            raise Failure("XGIP pad imports")
    return meta


def pairs(meta):
    for directory in (OUT, OUT / "r1"):
        image = (directory / "xgip.mod").read_bytes()
        header = dict(zip(HEADER_FIELDS, struct.unpack_from("<36I", image)))
        if (header["ID"] != 25 or header["ABI"] != meta["module_abi_gen"] or
                header["IMPORT_COUNT"] != len(meta["imports"]) or header["IMAGE_SIZE"] != len(image) or
                header["PAIR_CRC"] != pair_crc((directory / "vmkernel.lz4").read_bytes())):
            raise Failure("XGIP kernel pair")


def verify(config):
    make(str(TABLE), str(OUT / "xgip/xgip_imports.json"))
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
                       usb / "hid_report.c", usb / "usb_enum.c", usb / "usb_cfgparse.c", usb / "usb_xfer.c",
                       usb / "usb_detach.c", usb / "ohci_done.c", usb / "xgip_pad.c"]
        classes = ["-Isys/arch/x86", usb / "xgip_body.c", usb / "usbkbd_body.c", usb / "usbmouse_body.c"]
        for name, extra in [("xgip", classes), ("xusb", enumeration),
                            ("usb_clock", ["-Isys/arch/x86", usb / "usb_service.c", usb / "usb_xfer.c"]),
                            ("usb_kheap", KHEAP)]:
            exe = Path(tmp) / name
            subprocess.run([*common, fixture / (name + ".c"), *extra, "-o", exe], check=True)
            run = subprocess.run(["qemu-i386", exe], timeout=10)
            if run.returncode:
                raise Failure(f"{name} assertion {run.returncode} failed")

    build(config)
    pairs(meta)


if __name__ == "__main__":
    main(build, verify)
