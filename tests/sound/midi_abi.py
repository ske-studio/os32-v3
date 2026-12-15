"""Exercise the current SDK against the packaged sound image."""
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.sound.midi_host import run, main, CC, FLAGS, FIX, SND, ROOT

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
    subprocess.run([sys.executable, "-B", "sdk/link_guard.py", "--target", "x86-pc98",
                    "--ar", CC.with_name("i386-elf-ar"), CC.with_name("i386-elf-ld"),
                    "-m", "elf_i386", "--defsym=__os32_sound_image=1", "-T", "sdk/link/shlib.ld",
                    "--nmagic", "--gc-sections", "-u", "sndl_mix_render", "-u", "sndl_mix_finish",
                    "-u", "sndl_mix_played", "-u", "sndl_mix_position", "-o", elf, *objs], check=True)
    subprocess.run([CC.with_name("i386-elf-objcopy"), "-O", "binary", elf, raw], check=True)
    subprocess.run([sys.executable, "-B", tmp / "tools/mkshlib.py", raw, image,
                    "--elf", elf, "--entries", entries], check=True)
    return image


def verify(config):
    with tempfile.TemporaryDirectory() as folder:
        tmp = Path(folder)
        image = package(tmp)
        asm = tmp / "image.S"
        asm.write_text('.section .sound,"awx"\n.global sound\nsound:\n'
                       f'.incbin "{image}",64\n.space 65536\n')
        exe = tmp / "app"
        subprocess.run([CC, *FLAGS, FIX / "abi.c", asm,
                        "sdk/sndl/stub.c",
                        "-Wl,--section-start=.sound=0x80080000,--undefined=sound",
                        "-o", exe], check=True)
        run(exe, "MIDI image compatibility")


if __name__ == "__main__":
    main(lambda config: None, verify)
