"""Observe sound initialization on the normal PC-98 boot path."""
from pathlib import Path
import re
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import main
from tools.ops.kernel_includes import include_flags


def verify(config):
    pc98 = ROOT / "sys/platform/pc98"
    machine = (pc98 / "kernel.c").read_text().split("void platform_boot_peripherals(void)", 1)[1]
    machine = re.sub(r'/\*.*?\*/|"(?:\\.|[^"\\])*"', '', machine, flags=re.S)
    calls = re.findall(r'\b(fm_module_load|pcm_module_load)\(\);', machine)
    if calls != ["fm_module_load", "pcm_module_load"]:
        raise RuntimeError("PCM boot order")
    if not re.search(r'if\s*\(memory_boot_dma_available\(\)\)\s*\{?\s*pcm_module_load\(\);', machine):
        raise RuntimeError("PCM boot DMA gate")

    start = machine.index("int snd_rc = fm_module_load();")
    end = machine.index("tvram_print", start)
    # The common boot order registers the software OPNA after the peripherals.
    common = (ROOT / "sys/kern/init/kernel_start.c").read_text().split("platform_boot_peripherals();", 1)[1]
    soft = re.search(r'\bsoft_opna_register\(\);', common)
    if not soft:
        raise RuntimeError("PCM boot software OPNA")
    with tempfile.TemporaryDirectory() as tmp:
        (Path(tmp) / "boot_calls.inc").write_text(machine[start:end] + soft[0])
        subprocess.run([sys.executable, "-B", "tools/gen_sqlite_imports.py", "--module", "pcm",
                        "--out-dir", tmp], check=True)
        exe = Path(tmp) / "boot"
        cc = ["gcc", "-m32", "-std=gnu11", "-O2", "-nostdlib", "-static",
              "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
              "-fno-pie", "-no-pie", "-ffreestanding", "-fno-stack-protector",
              "-DTICK_PROBE", "-D__cdecl=", "-I" + tmp, "-I."]
        includes = include_flags(ROOT)
        subprocess.run([*cc, "-Itests/support/fixtures/fm_probe", *includes,
                        "tests/support/fixtures/pcm_route/boot.c",
                        "sys/kern/module/module_image.c", "-o", exe], check=True)
        rc = subprocess.run(["qemu-i386", exe]).returncode
        if rc == 3:
            raise RuntimeError("previous PCM facade reached entry")
        if rc == 2:
            raise RuntimeError("WSS diagnostic window")
        if rc:
            raise RuntimeError("PCM boot admission")

        exe = Path(tmp) / "wss_timeout"
        codec = "sys/dev/sound/cs4231"
        subprocess.run([*cc, "-DOS32_PCM_MODULE", "-Itests/support/fixtures/pcm_route", *includes,
                        "tests/support/fixtures/pcm_route/wss_timeout.c",
                        *[f"{codec}/pcm_{name}.c" for name in ("body", "hw", "cs4231", "cs4231_math")],
                        *[f"sys/hal/sound/snd2_{name}.c" for name in
                          ("reg", "caps", "stream", "stg", "seg", "v1")],
                        "sys/kern/irq/irq.c", "sys/kern/irq/irq_math.c", "sys/kern/kstring_c.c",
                        "sys/dev/dma/dma8237.c", "sys/dev/dma/dma8237_math.c", "lib/dma_contract.c",
                        "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: None, verify)
