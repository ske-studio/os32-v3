"""Run the imported programs with newlib and a Linux user-mode syscall fixture."""
import binascii
import gzip
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, require

RT = Path("tests/support/fixtures/utils/runtime.c")
BRIDGE = Path("userland/cmds/utils")


def build_commands(out, pc):
    root = Path(os.environ["CROSS_DIR" if pc else "PPC_CROSS_DIR"])
    cc = [root / ("bin/i386-elf-gcc" if pc else "bin/powerpc-elf-gcc")]
    cc += ["-march=i386"] if pc else ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi"]
    cc += ["-Os", "-fsigned-char", "-ffunction-sections", "-fdata-sections", "-I."]

    def compile_one(src):
        obj = out / (src.stem + ".o")
        flags = []
        if "sbase" in src.parts:
            flags = ["-include", BRIDGE / "compat.h"]
            if src.stem in ("cmp", "cksum", "printf", "od"):
                flags += ["-include", BRIDGE / "format.h"]
            elif src.stem == "uuencode":
                flags += ["-include", BRIDGE / "uuencode.h"]
        elif "nkf" in src.parts:
            flags = ["-include", BRIDGE / "nkf.h"]
        elif "zlib" in src.parts:
            flags = ["-Ilib/zlib", "-DHAVE_UNISTD_H"]
            if src.stem == "gzwrite":
                flags += ["-include", BRIDGE / "zlib.h"]
        subprocess.run([*cc, *flags, "-c", src, "-o", obj], check=True)
        return obj

    rt = compile_one(RT)
    sbase = Path("lib/sbase")
    helpers = [compile_one(p) for p in sorted(sbase.glob("lib*/*.c"))]
    zlib = [compile_one(p) for p in sorted(Path("lib/zlib").glob("*.c"))]
    commands = {p.stem: [compile_one(p), *helpers] for p in sorted(sbase.glob("*.c"))}
    commands["gzip"] = [compile_one(Path("lib/zlib/test/minigzip.c")), *zlib]
    commands["gunzip"] = [compile_one(BRIDGE / "gunzip.c"), *commands["gzip"]]
    commands["nkf"] = [compile_one(p) for p in sorted(Path("lib/nkf").glob("*.c"))]
    for name, objects in commands.items():
        extra = ["-Wl,-u,_printf_float"] if name in ("seq", "printf") else []
        if name == "gunzip":
            extra.append("-Wl,--wrap=main")
        subprocess.run([*cc, "-nostdlib", "-Wl,--gc-sections", *extra, rt, *objects,
                        "-lc", "-lgcc", "-o", out / name], check=True)


def verify(config):
    pc = config == "pc98"
    runner = "qemu-i386" if pc else "qemu-ppc"
    out = Path(os.environ["OS32_VERIFY_OUT"]).resolve()
    build_commands(out, pc)
    (out / "a").write_bytes(b"a 1\nb 2\n")
    (out / "b").write_bytes(b"a 3\nc 4\n")

    def run(args, data=b"", host=False, status=0):
        argv = args.split()
        cmd = argv if host else [runner, out / argv[0], *argv[1:]]
        res = subprocess.run(cmd, cwd=out, input=data, capture_output=True, timeout=15,
                             env=dict(os.environ, LC_ALL="C.UTF-8"))
        if res.returncode != status:
            raise Failure(f"{args} exit {res.returncode}: {res.stderr[:160]!r}")
        return res.stdout

    def check(args, data=b"", expected=None):
        if expected is None:
            expected = run(args, data, host=True)
        got = run(args, data)
        if got != expected:
            raise Failure(f"{args} output mismatch: {got[:120]!r} != {expected[:120]!r}")

    block = bytes(range(256)) * 4096
    for data in (b"", b"abc", block):
        for name in ("sha256sum", "md5sum"):
            check(name, data, run(name, data, True).replace(b"  -", b"  <stdin>"))
        check("cksum", data)
    for args in ("cmp a a", "comm a b", "join a b", "paste a b", "seq 0.5 0.5 2",
                 "printf %d/%.1f 42 1.5"):
        check(args)
    run("cmp -s a b", status=1)
    if run("cmp a b", status=1) != run("cmp a b", host=True, status=1):
        raise Failure("cmp byte or line mismatch")
    for args, data in (("uniq", b"a\na\nb\n"), ("expand", b"\ta\n"),
                       ("unexpand", b"        a\n"), ("strings", b"\0hello\0"),
                       ("tsort", b"a b\nb c\n"), ("tr a b", "日本a\n".encode())):
        check(args, data)
    # GNU cut -c and fold count bytes on some hosts.
    check("cut -c 2", "日本a\n".encode(), "本\n".encode())
    check("fold -w 2", "日本a\n".encode(), "日本\na\n".encode())
    check("od -e -b", b"abc", run("od -b", b"abc", True))
    check("rev", "日本語a\nabc".encode(), "a語本日\ncba".encode())
    check("uuencode out", b"abc", b"begin 644 out\n" + binascii.b2a_uu(b"abc") + b"`\nend\n")
    for data in (b"abc", b"a", block[:100]):
        lines = [binascii.b2a_base64(data[i:i + 45]) for i in range(0, len(data), 45)]
        check("uuencode -m out", data, b"begin-base64 644 out\n" + b"".join(lines) + b"====\n")
    run("split -l 1 a x")
    run("split -l 1 a y", host=True)
    for suffix in ("aa", "ab"):
        if (out / ("x" + suffix)).read_bytes() != (out / ("y" + suffix)).read_bytes():
            raise Failure("split output mismatch")
    # The fixture's write returns 0 for a full target, as OS32 FAT and pipes do.
    with open("/dev/full", "wb") as full:
        try:
            res = subprocess.run([runner, out / "gzip"], input=block, stdout=full,
                                 stderr=subprocess.PIPE, timeout=15)
        except subprocess.TimeoutExpired:
            raise Failure("gzip to a full target did not stop")
    if res.returncode != 1:
        raise Failure(f"gzip to a full target exit {res.returncode}")
    packed = run("gzip", block)
    check("gunzip", packed, block)
    check("gunzip", gzip.compress(block), block)
    run("gunzip", packed[:-8] + bytes(8), status=1)
    for code, encoding in (("s", "shift_jis"), ("e", "euc_jp"), ("j", "iso2022_jp")):
        text = "日本語\n"
        check("nkf -W" + code, text.encode(), text.encode(encoding))
        check("nkf -" + code.upper() + "w", text.encode(encoding), text.encode())


if __name__ == "__main__":
    main(lambda config: require(RT), verify)
