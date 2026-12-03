"""Link and run the PC-98 boot checks moved to weekly freestanding fixtures."""
from pathlib import Path
import subprocess
import tempfile

from tests.support.media import Failure, main
from tools.ops.kernel_includes import include_flags


def host_check(name, sources, *, kstring=False, cflags=()):
    def verify(config):
        with tempfile.TemporaryDirectory() as temp:
            objects = []
            if kstring:
                asm = Path(temp) / "kstring.o"
                subprocess.run(["nasm", "-f", "elf32", "sys/kern/kstring_asm.asm",
                                "-o", asm], check=True)
                objects.append(asm)
            exe = Path(temp) / name
            subprocess.run([
                "gcc", "-m32", "-march=i386", "-std=gnu11", "-O2", "-ffreestanding",
                "-fno-builtin", "-nostdlib", "-static", "-fno-pie", "-no-pie",
                "-fno-stack-protector", "-ffunction-sections", "-Wl,--gc-sections",
                "-Werror=implicit-function-declaration", "-I.", *include_flags(Path.cwd()),
                *cflags, "tests/support/fixtures/install_replace/start.S",
                f"tests/support/fixtures/kselftest/{name}.c", *sources, *objects, "-o", exe,
            ], check=True)
            try:
                subprocess.run(["qemu-i386", exe], check=True, timeout=5)
            except subprocess.TimeoutExpired as exc:
                raise Failure(f"{name} timed out") from exc

    main(lambda config: None, verify)
