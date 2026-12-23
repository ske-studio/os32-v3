"""PPC_SOUND_DESIGN §2–3. OF capture and paired PowerPC module."""
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, PPC_MAKE, main, make
from tools.module_schema import COMPONENTS, HEADER_FIELDS, MODULE_RECORD_CAP

MOD = Path("build/out/ppc-powermac/awacs/awacs.mod")


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "tree"
        subprocess.run(["gcc", "-m32", "-O2", "-D__cdecl=", "-ffunction-sections", "-ffreestanding",
                        "-nostdlib", "-static", "-fno-pie", "-no-pie", "-fno-stack-protector",
                        "-Wl,--gc-sections", "-I.", "-Isys/platform/powermac", "-Isys/arch/ppc",
                        "-Isys/include", "-Isys/kern", "-Isdk/include/os32",
                        "tests/support/fixtures/awacs_boot/tree.c", "sys/platform/powermac/via_tree.c",
                        "sys/platform/powermac/snd_tree.c", "sys/kern/kstring_c.c", "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True, timeout=10)
    policy = [(r["module_id"], r["path"]) for r in COMPONENTS if r["name"] == "AWACS"]
    if MODULE_RECORD_CAP != 17 or policy != [(16, "/boot/awacs.mod")]:
        raise Failure("AWACS policy")
    subprocess.run([sys.executable, "-B", "tools/gen_module_schema.py", "--check"], check=True)
    make(*PPC_MAKE, "IMAGE=powermac", str(MOD))
    data = MOD.read_bytes()
    h = dict(zip(HEADER_FIELDS, struct.unpack_from("<36I", data)))
    off = h["NAMES_OFF"]
    names = data[off:off+h["NAMES_SIZE"]].split(b"\0")
    imports = json.loads(MOD.with_name("awacs_imports.json").read_text())["imports"]
    if (h["ID"] != 16 or h["IMPORT_COUNT"] != 2 or names[:2] != [b"snd2_advance", b"tick_pcm_set"]
            or [(r["symbol"], r["irq"]) for r in imports] != [("snd2_advance", True), ("tick_pcm_set", False)]):
        raise Failure("AWACS imports")


if __name__ == "__main__":
    main(lambda config: None, verify)
