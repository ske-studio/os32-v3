"""Run the imported programs with newlib and a Linux user-mode syscall fixture."""
import binascii
import gzip
import os
from contextlib import nullcontext
from pathlib import Path
import subprocess
import sys
import tarfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.messages import message_include
from tests.support.media import Failure, main, require

RT = Path("tests/support/fixtures/utils/runtime.c")
BRIDGE = Path("userland/cmds/utils")


def build_commands(out, pc):
    root = Path(os.environ["CROSS_DIR" if pc else "PPC_CROSS_DIR"])
    cc = [root / ("bin/i386-elf-gcc" if pc else "bin/powerpc-elf-gcc")]
    cc += ["-march=i386"] if pc else ["-mcpu=750", "-mhard-float", "-mcall-sysv", "-mno-eabi"]
    cc += ["-Os", "-fsigned-char", "-ffunction-sections", "-fdata-sections", "-I."]

    messages = message_include(out)
    if pc:
        subprocess.run([*cc, "-nostdlib", "-Wl,--gc-sections", "-Isdk/include",
                        "-Isdk/include/os32", "-Iuserland/lib", RT.with_name("crt_stat.c"),
                        "-o", out / "crt_stat"], check=True)
        subprocess.run(["qemu-i386", out / "crt_stat"], check=True)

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
        if src.stem in ("md5sum", "sha256sum", "minigzip"):
            flags += ["-Isdk/include/os32", "-include", BRIDGE / "largefile.h"]
        subprocess.run([*cc, *flags, "-c", src, "-o", obj], check=True)
        return obj

    for name in ("stat", "du", "tar", "tail", "head", "hexdump", "wc", "grep"):
        extra = ["lib/microtar/microtar.c", "-DMTAR_NO_STDIO"] if name == "tar" else []
        subprocess.run([*cc, "-nostdlib", "-Wl,--gc-sections", "-DLARGE_COMMAND",
                        "-Isdk/include/os32", "-Iuserland/lib", "-Ilib/microtar", messages,
                        RT, BRIDGE.parent / (name + ".c"), *extra, "-lc", "-lgcc", "-o", out / name],
                       check=True)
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

    if not run("stat big").startswith(b"big: FILE size=10737418240 "):
        raise Failure("stat size above 4 GiB")
    check("du .", expected=b"10737418240  .\n")
    check("head big", expected=b"X")
    if run("head overflow", status=1) != b"head: overflow: file too large\n":
        raise Failure("head size limit")
    if run("tar c archive big", status=1) != b"tar: big: too large (max 2047 MiB)\n":
        raise Failure("tar size limit")
    if run("tar c partial.tar unreadable", status=1) != b"tar: unreadable: read error\n":
        raise Failure("tar directory read error")
    if (out / "partial.tar").exists():
        raise Failure("tar retained incomplete new archive")
    (out / "a.tar").write_bytes(b"old archive")
    run("tar c a.tar a.tar b")
    with tarfile.open(out / "a.tar") as archive:
        if (archive.getnames() != ["a.tar", "b"] or archive.getmember("a.tar").size != 0 or
                archive.extractfile("b").read() != (out / "b").read_bytes()):
            raise Failure("tar with the existing archive as first input")
    check("wc big", expected=b" 0 1 1 big\n")
    check("grep X big", expected=b"X\n")
    for args in ("tail overflow", "wc overflow", "grep X overflow", "hexdump big"):
        name, *_, path = args.split()
        if run(args, status=1) != f"{name}: {path}: file too large\n".encode():
            raise Failure(args + " size limit")

    for name in ("wc", "tail", "grep X", "hexdump"):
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

    check("wc", b"", b"      0\n")
    check("grep -vc x", b"x\ny\n", b"1\n")
    check("hexdump", b"", b"")
    check("tail -1", b"old\n" + b"x" * 65536, b"x" * 65536)
    # Put a word across 64 KiB and a second match in the final partial line.
    data = b"x\n" * 32765 + b"one needle end\n"
    data += b"other text\n" * 12222
    data = data.ljust(200000 - len(b"\nlast needle"), b"x") + b"\nlast needle"
    (out / "long").write_bytes(data)
    lines = data.splitlines(keepends=True)
    counts = b" %d %d %d" % (data.count(b"\n"), len(data.split()), len(data))
    check("wc long", expected=counts + b" long\n")
    check("wc", data, counts + b"\n")
    matches = [str(i).encode() + b":" + line.rstrip(b"\n") + b"\n"
               for i, line in enumerate(lines, 1) if b"needle" in line]
    if run("grep -n needle long") != b"".join(matches):
        raise Failure("grep lost split line")
    check("grep -c needle", data, f"{len(matches)}\n".encode())
    check("grep -n last long", expected=matches[-1])
    suffix = b"".join(lines[-7000:])
    if run("tail -7000 long") != suffix or run("tail -7000", redirect="long") != suffix:
        raise Failure("tail missed file end")
    check("tail -1 big", expected=b"X\n")
    check("tail -2", data, b"".join(lines[-2:]))
    warning = b"tail: requested lines exceed the last 64 KiB of pipe input\n"
    if run("tail -7000", data, status=1, error=warning) != data[-65536:]:
        raise Failure("tail pipe suffix")
    check("hexdump long", expected=dump(data))
    check("hexdump -n 65539", data, dump(data[:65539]))
    for sample in (b"", b"a\nb\n", b"a\nb", b"x" * 65536, b"x" * 65537 + b"\n"):
        (out / "lines").write_bytes(sample)
        check("tail -1 lines", expected=b"".join(sample.splitlines(True)[-1:]))

    block = bytes(range(256)) * 4096
    for data in (b"", b"abc", block):
        for name in ("sha256sum", "md5sum"):
            check(name, data, run(name, data, True).replace(b"  -", b"  <stdin>"))
        check("cksum", data)
    for args in ("cmp a a", "comm a b", "join a b", "paste a b", "seq 0.5 0.5 2",
                 "printf %d/%.1f 42 1.5"):
        check(args)
    run("cksum overflow", status=1)
    run("cmp overflow b", status=2)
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
