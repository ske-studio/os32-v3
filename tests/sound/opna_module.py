"""Run the paired PC-98 module through the real loader and MUCOM player."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.sound.mucom88_pcm import reference_pcm
from tests.support.messages import message_include
from tests.support.media import Failure, main, make
from tools.ops.kernel_includes import include_flags

MUCOM = "build/out/mucom-build/i686-os32-none/release/libmucom88.a"
FIXTURE = Path("tests/support/fixtures/mucom88")


def build(config):
    make("build/out/opna.mod", "build/out/rhythm.pak", MUCOM)


def verify(config):
    with tempfile.TemporaryDirectory() as tmp:
        out = Path(tmp)
        asm = out / "assets.asm"
        asm.write_text("section .rodata\n" + "".join(
            f'global {sym}, {sym}_end\n{sym}: incbin "{path}"\n{sym}_end:\n'
            for sym, path in (("mod", "build/out/opna.mod"), ("pack", "build/out/rhythm.pak"),
                              ("song", FIXTURE / "reference/sampl1.mub"))) +
            "section .arena nobits alloc exec write align=4096\nglobal arena\narena: resb 2097152\n")
        for src, name in ((asm, "assets.o"), ("sys/kern/kstring_asm.asm", "strings.o")):
            subprocess.run(["nasm", "-felf32", src, "-o", out / name], check=True)
        cc = Path(os.environ["CROSS_DIR"]) / "bin/i386-elf-gcc"
        dev = Path("sys/dev/sound/soft_opna")
        subprocess.run([cc, message_include(tmp), "-m32", "-nostdlib", "-static", "-ffreestanding", "-O2",
                        "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                        "-Ibuild/out/opna", "-Isdk/include", "-Iuserland/lib/snd", *include_flags(ROOT),
                        FIXTURE / "module.c", FIXTURE / "module_player.c",
                        "sys/kern/module/module_image.c", "sys/kern/module/module_part.c", "sys/kern/module/module_runtime.c",
                        "sys/hal/sound/snd2_chip.c", "build/out/opna/opna_kexports.c",
                        dev / "opna_module.c", dev / "soft_opna.c", dev / "soft_opna_chip.c",
                        dev / "soft_opna_run.c", out / "assets.o", out / "strings.o", MUCOM,
                        "-o", out / "test"], check=True)
        result = subprocess.run(["qemu-i386", out / "test"], stdout=subprocess.PIPE, timeout=60)
        if result.returncode:
            raise Failure({2: "missing module open", 3: "prefix rollback", 4: "retry open",
                           5: "module reopened"}.get(result.returncode, f"player exit {result.returncode}"))
        if result.stdout != reference_pcm("sampl1"):
            raise Failure("sampl1 PCM differs")


if __name__ == "__main__":
    main(build, verify)
