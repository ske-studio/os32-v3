"""Exercise the current SDK against the packaged sound image."""
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.midi_host import run, main, CC, FLAGS, FIX, SND, ROOT
from tools.gen_memmap import Macros, read_defines
from tools.ops.kernel_includes import include_flags


def package(tmp):
    entries = tmp / SND / "entries.inc"
    entries.parent.mkdir(parents=True)
    shutil.copy(SND / "entries.inc", entries)
    table = Path("sdk/include/os32/os32_sndl_table.h")
    (tmp / table).parent.mkdir(parents=True)
    shutil.copy(table, tmp / table)
    for path in ["sdk/crt/generations.inc", "tools/mkshlib.py", "sdk/os32x_hdr.py",
                 "sdk/os32_generations.py", "sdk/link_guard.py", "sdk/target_profile.py"]:
        (tmp / path).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(path, tmp / path)
    header = tmp / "header.o"
    subprocess.run(["nasm", "-felf32", ROOT / SND / "header.asm", "-o", header],
                   cwd=tmp, check=True)
    objs = [header]
    sources = ["mix", "render", "pump", "chip", "midi", "midi_host"]
    for src in [SND / (name + ".c") for name in sources] + [Path("lib/divdi3.c")]:
        obj = tmp / src.with_suffix(".o").name
        subprocess.run([CC, *FLAGS, "-include", "sdk/include/os32/os32_unit_stamp.h", "-O2",
                        "-D__OS32_USERLAND__", "-Isys/include", "-march=i386", "-fPIC", "-c", src, "-o", obj],
                       check=True)
        objs.append(obj)
    elf = tmp / "sound.elf"
    raw = tmp / "sound.raw"
    image = tmp / "sound.shlib"
    for name, base in (("sound", 0), ("alt", 0x01000000)):
        output = tmp / (name + ".elf")
        subprocess.run([sys.executable, "-B", "sdk/link_guard.py", "--target", "x86-pc98",
                        "--ar", CC.with_name("i386-elf-ar"), CC.with_name("i386-elf-ld"),
                        "-m", "elf_i386", f"--defsym=__os32_shlib_base={base}", "-T", "sdk/link/shlib.ld",
                        "--nmagic", "--gc-sections", "-u", "sndl_mix_render", "-u", "sndl_mix_finish",
                        "-u", "sndl_mix_played", "-u", "sndl_mix_position", "-o", output, *objs], check=True)
        subprocess.run([CC.with_name("i386-elf-objcopy"), "-O", "binary", output,
                        output.with_suffix(".raw")], check=True)
    subprocess.run([sys.executable, "-B", tmp / "tools/mkshlib.py", raw, image,
                    "--elf", elf, "--alt", tmp / "alt.raw", "--entries", entries], check=True)
    return image


def verify(config):
    memory = Macros(read_defines("sys/include/memmap.h"), {})
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        image = package(tmp)
        capacity = sum(struct.unpack_from("<II", image.read_bytes(), 20))
        base = (memory.get("MEM_APP_STACK_TOP") - capacity) & -65536
        capacity = memory.get("MEM_APP_STACK_TOP") - base
        asm = tmp / "image.S"
        asm.write_text('.section .rodata\n.global packed, packed_end\npacked:\n'
                       f'.incbin "{image}"\npacked_end:\n'
                       f'.section .sound,"awx"\n.global sound\nsound:\n.space {capacity}\n')
        exe = tmp / "app"
        subprocess.run([CC, *FLAGS, *include_flags(ROOT), FIX / "abi.c", asm,
                        "tests/support/fixtures/shlib_load.c", "sys/kern/exec/os32x_hdr.c",
                        "-I.",
                        f"-Wl,--section-start=.sound={base:#x},--undefined=sound",
                        "-o", exe], check=True)
        run(exe, "MIDI image compatibility")


if __name__ == "__main__":
    main(lambda config: None, verify)
