from pathlib import Path
import json
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT), str(ROOT / "tools")]
import mkmod
from tests.support.media import Failure, main, make
from tools.ops.kernel_includes import include_flags


def verify(config):
    directory = Path("build/out/v86")
    elf_data = (directory / "v86.elf").read_bytes()
    metadata = json.loads((directory / "v86_imports.json").read_text())
    elf = mkmod.Elf(elf_data)
    offsets = [elf.symbol("v86_mouse_" + name)["value"] for name in ("move", "buttons", "tick")]
    policy = mkmod.POLICIES[8]
    if policy["ops_slots"] != 1:
        raise Failure("outer V86 ops")
    policy["ops_slots"] = 26
    try:
        mkmod.build(elf_data, metadata, Path("build/out/vmkernel.lz4").read_bytes(), 0, 0, module_id=8)
    except ValueError as exc:
        if str(exc) != "invalid module ops size":
            raise
    else:
        raise Failure("accepted outer V86 ops with 26 slots")
    finally:
        policy["ops_slots"] = 1

    with tempfile.TemporaryDirectory() as tmp:
        source = Path(tmp) / "pack.S"
        # Imports unused during module initialization trap if called.
        weak = [f'.weak {row["symbol"]}\n.set {row["symbol"]},unused_import'
                for row in metadata["imports"]]
        source.write_text('\n'.join([
            '.data', '.balign 4', '.global pack,pack_end', 'pack:',
            '.incbin "build/out/v86.mod"', 'pack_end:', '.balign 4', '.global mouse_offsets',
            'mouse_offsets:', '.long ' + ','.join(map(str, offsets)),
            '.section .arena,"awx",@nobits', '.balign 4096', '.global arena', 'arena: .skip 81920',
            '.text', 'unused_import: ud2', *weak, '.section .note.GNU-stack,"",@progbits', ''
        ]))
        obj = Path(tmp) / "kstring.o"
        subprocess.run(["nasm", "-felf32", "sys/kern/kstring_asm.asm", "-o", obj], check=True)
        exe = Path(tmp) / "load"
        subprocess.run(["gcc", "-m32", "-O2", "-nostdlib", "-static", "-ffreestanding",
                        "-ffunction-sections", "-fdata-sections", "-fno-pie", "-no-pie",
                        "-fno-stack-protector", "-Wl,--gc-sections", "-D__cdecl=", "-I.",
                        "-Isys/platform/pc98/legacy", "-I" + str(directory), *include_flags(ROOT),
                        "tests/support/fixtures/fm_control/mouse_pack.c", directory / "v86_kexports.c",
                        "sys/kern/module/module_image.c", "sys/kern/module/module_runtime.c",
                        obj, source, "-o", exe], check=True)
        subprocess.run(["qemu-i386", exe], check=True)


if __name__ == "__main__":
    main(lambda config: make("build/out/v86.mod"), verify)
