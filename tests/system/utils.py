"""Run core commands with newlib and a Linux user-mode syscall fixture."""
import os
from contextlib import nullcontext
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main, require

RT = Path("tests/support/fixtures/utils/runtime.c")


def compiler(pc):
    root = Path(os.environ["CROSS_DIR" if pc else "PPC_CROSS_DIR"])
    cc = [root / ("bin/i386-elf-gcc" if pc else "bin/powerpc-elf-gcc")]
    cc += ["-march=i386"] if pc else ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi"]
    cc += ["-Os", "-fsigned-char", "-ffunction-sections", "-fdata-sections", "-I."]
    return cc


def build_commands(out, pc):
    cc = compiler(pc)
    messages = message_include(out)
    if pc:
        subprocess.run([*cc, "-nostdlib", "-Wl,--gc-sections", "-Isdk/include",
                        "-Isdk/include/os32", "-Iuserland/lib", RT.with_name("crt_stat.c"),
                        "-o", out / "crt_stat"], check=True)
        subprocess.run(["qemu-i386", out / "crt_stat"], check=True)

    for name in ("hexdump", "grep"):
        subprocess.run([*cc, "-nostdlib", "-Wl,--gc-sections", "-DLARGE_COMMAND",
                        "-Isdk/include/os32", "-Iuserland/lib", messages,
                        RT, "userland/lib/rt/out.c", Path("userland/cmds") / (name + ".c"), "-lc", "-lgcc", "-o", out / name],
                       check=True)


def fixture(config):
    pc = config == "pc98"
    runner = "qemu-i386" if pc else "qemu-ppc"
    out = Path(os.environ["OS32_VERIFY_OUT"]).resolve()
    (out / "a").write_bytes(b"a 1\nb 2\n")
    (out / "b").write_bytes(b"a 3\nc 4\n")

    def run(args, data=b"", host=False, status=0, error=None, redirect=None):
        argv = args.split()
        cmd = argv if host else [runner, out / argv[0], *argv[1:]]
        with (out / redirect).open("rb") if redirect else nullcontext() as stream:
            res = subprocess.run(cmd, cwd=out, stdin=stream if redirect else None,
                                 input=None if redirect else data, capture_output=True, timeout=15,
                                 env=dict(os.environ, LC_ALL="C.UTF-8"))
        if error is not None and res.stderr != error:
            raise Failure(f"{args} error mismatch: {res.stderr[:160]!r}")
        if res.returncode != status:
            raise Failure(f"{args} exit {res.returncode}: {res.stderr[:160]!r}")
        if "overflow" in argv and argv[0] in ("cksum", "cmp") and b"file too large" not in res.stderr.lower():
            raise Failure(f"{args} diagnostic: {res.stderr!r}")
        return res.stdout

    def check(args, data=b"", expected=None):
        if expected is None:
            expected = run(args, data, host=True)
        got = run(args, data)
        if got != expected:
            raise Failure(f"{args} output mismatch: {got[:120]!r} != {expected[:120]!r}")

    return runner, out, run, check


def long_input(out):
    # Put a word across 64 KiB and a second match in the final partial line.
    data = b"x\n" * 32765 + b"one needle end\n"
    data += b"other text\n" * 12222
    data = data.ljust(200000 - len(b"\nlast needle"), b"x") + b"\nlast needle"
    (out / "long").write_bytes(data)
    lines = data.splitlines(keepends=True)
    return data, lines


def verify(config):
    runner, out, run, check = fixture(config)
    build_commands(out, config == "pc98")
    check("grep X big", expected=b"X\n")
    for args in ("grep X overflow", "hexdump big"):
        name, *_, path = args.split()
        if run(args, status=1) != f"{name}: {path}: file too large\n".encode():
            raise Failure(args + " size limit")

    for name in ("grep X", "hexdump"):
        check_name = name.split()[0]
        if run(name + " bad", status=1) != f"{check_name}: bad: read failed\n".encode():
            raise Failure(name + " read error")

    def dump(data):
        rows = []
        for offset in range(0, len(data), 16):
            part = data[offset:offset + 16]
            cols = " ".join(group.hex(" ").ljust(23) + " " for group in (part[:8], part[8:]))
            chars = "".join(chr(c) if 32 <= c <= 126 else "." for c in part)
            rows.append(f"{offset:08x}  {cols} |{chars}|\n")
        return ("".join(rows) + f"{len(data):08x}\n").encode()

    check("grep -vc x", b"x\ny\n", b"1\n")
    check("hexdump", b"", b"")
    data, lines = long_input(out)
    matches = [str(i).encode() + b":" + line.rstrip(b"\n") + b"\n"
               for i, line in enumerate(lines, 1) if b"needle" in line]
    if run("grep -n needle long") != b"".join(matches):
        raise Failure("grep lost split line")
    check("grep -c needle", data, f"{len(matches)}\n".encode())
    check("grep -n last long", expected=matches[-1])
    check("hexdump long", expected=dump(data))
    check("hexdump -n 65539", data, dump(data[:65539]))

if __name__ == "__main__":
    main(lambda config: require(RT), verify)
