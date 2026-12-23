"""PPC_7400_DESIGN §6. Privileged operations are recorded by the host fixture."""
from pathlib import Path
import hashlib
import os
import subprocess
import struct
import tempfile
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main

FIXTURE = Path("tests/support/fixtures/ppc_cpu")
PPC = Path("sys/arch/ppc")


def check_objects(out):
    # Stage A captured both relocatable files twice with these Make targets.
    # kernel_cpu.o was recaptured when the branch prediction bits were added (2026-12-23).
    kernel = out / "product"
    mmu = out / "standalone"
    kernel_obj = kernel / PPC / "kernel_cpu.o"
    setup_obj = mmu / "mmu-3-0" / PPC / "cpu_setup.o"
    subprocess.run(["make", "ARCH=ppc", "PLATFORM=powermac", "IMAGE=powermac",
                    f"KB_OUT={kernel}", kernel_obj], check=True)
    cross = Path(os.environ.get("PPC_CROSS_DIR", Path.home() / "opt/cross-ppc"))
    subprocess.run(["make", "-f", "build/ppc.mk", f"CROSS_DIR={cross}",
                    "MMU_STAGE=3", "MMU_MODE=0", f"OUT={mmu}", setup_obj], check=True)
    for obj, digest in (
        (kernel_obj, "0344ed54ef17b3d5b33b2f6dd54fea2966795fb1370577f80b161cde6d95562c"),
        (setup_obj, "982066ee7618ee3e3c4220899c7d904582247774ac749c33a9efae61f739c565"),
    ):
        if hashlib.sha256(obj.read_bytes()).hexdigest() != digest:
            raise Failure(f"stage A object mismatch {obj.name}")


def check_trace(out):
    exe = out / "ppc_cpu_trace"
    subprocess.run(["gcc", "-m32", "-march=i386", "-O2", "-flto", "-ffreestanding",
                    "-fno-pie", "-no-pie", "-fno-stack-protector", "-nostdlib", "-static", "-ffunction-sections", "-fdata-sections",
                    "-Wl,--gc-sections", "-DPPC_HPT_HOST_TEST", "-DPPC_CPU_HOST_TEST",
                    "-D__cdecl=", "-iquote", "sys/include", "-iquote", PPC,
                    "-I", "sys/platform/powermac", "-iquote", "sys/kern", "-iquote", "sys/kern/init", "-iquote", "sys/kern/mm",
                    "-iquote", "include", "-iquote", ".", FIXTURE / "trace.c",
                    "sys/platform/powermac/kernel_boot.c", "sys/kern/kstring_c.c",
                    *(PPC / f"{unit}.c" for unit in
                      ("cpu_7400", "kernel_cpu", "kernel_dec", "cpu_setup", "cpu_setup_7400")),
                    "-o", exe], check=True)
    result = subprocess.run(["qemu-i386", exe], capture_output=True, timeout=30)
    if result.returncode:
        raise Failure("new CPU classification or HID0")
    formats = {"mfpvr": " {0:08x}", "mfhid0": " {0:08x}", "mthid0": " {0:08x}",
               "mtspr": " {0} {1:08x}", "mtsr": " {0} {1:08x}", "ppc_bat_reset": " {0}",
               "ppc_bat_set": " {0} {1:08x} {2:08x}"}
    lines = []
    for name, a, b, c in struct.iter_unpack("<20sIII", result.stdout):
        op = name.rstrip(b"\0").decode()
        lines.append(op + formats.get(op, "").format(a, b, c))
    split = lines.index("new")
    old_trace = ("\n".join(lines[:split]) + "\n").encode()
    if old_trace != (FIXTURE / "old.trace").read_bytes():
        raise Failure("old SPR trace")
    expected = []
    for raw in (0x000c0209, 0x000c0000, 0x800c1104, 0x800cffff):
        expected.append(f"mfpvr {raw:08x}")
        expected.extend(["sync", "ppc_bat_reset 4", "sync", "isync", "sync",
                         "ppc_bat_set 0 00000012 00001ffe", "sync", "isync",
                         f"mfpvr {raw:08x}"])
        read = f"mfpvr {raw:08x}"
        expected.extend([read, "mfhid0 00000000", "detach", read, "dssall", "takeover", "pte", "sync",
                         "tlbie", "eieio", read, "dssall", "tlbsync", "sync",
                         read, "dssall", "nap"])
        for hid in (0, 0xffffffff, 0x12645678):
            expected.extend(["BAT", "sync"])
            expected.extend(f"mtspr {spr} 00000000" for spr in range(528, 544, 2))
            expected.extend(["sync", "isync", f"mfhid0 {hid:08x}", "sync",
                             f"mthid0 {(hid & ~0x00600000) | 0x00900000:08x}",
                             "sync", "isync"])
    expected.extend(["mfpvr 00080000", "mfpvr ffffffff"])
    if lines[split+1:] != expected:
        raise Failure("new SPR trace")
    return old_trace


def verify(config):
    with tempfile.TemporaryDirectory(dir=os.environ.get("OS32_VERIFY_OUT")) as directory:
        out = Path(directory).resolve()
        check_trace(out)
        check_objects(out)


if __name__ == "__main__":
    main(lambda config: None, verify)
