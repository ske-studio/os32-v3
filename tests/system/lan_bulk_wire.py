"""期待の出所: LAN_BULK_DESIGN §2・§3 と追記 2026-12-19 §2・§5。"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.media import Failure, main

FIX = Path("tests/support/fixtures")


def vector_table():
    rows = []
    for line in (FIX / "lan_bulk_vectors.txt").read_text().splitlines():
        if not line or line.startswith("#"):
            continue
        op, kind, *chunks = line.split()
        wire = bytearray()
        for chunk in chunks:
            data, _, count = chunk.partition("*")
            wire.extend(bytes.fromhex(data) * int(count or 1))
        data = ", ".join(str(b) for b in wire)
        rows.append(f"{{LINK_OP_{op}, {kind}, {len(wire)}, {{{data}}}}}")
    return ("static const struct { unsigned op, kind, length; u8 bytes[1401]; } "
            "vectors[] = {\n" + ",\n".join(rows) + "\n};\n")


def verify(config):
    ppc = config == "powermac"
    prefix = os.environ.get("PPC_CROSS_DIR", "/home/hight/opt/cross-ppc")
    compiler = [f"{prefix}/bin/powerpc-elf-gcc", "-mcpu=750", "-msdata=none",
                "-D__PPC__"] if ppc else ["cc", "-m32", "-fno-pie"]
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "wire"
        (exe.parent / "lan_bulk_vectors.inc").write_text(vector_table())
        subprocess.run([*compiler, "-O1", "-ffreestanding", "-nostdlib", "-static",
                        "-I.", "-Isys/include", "-I", tmp, FIX / "lan_bulk_host.c",
                        FIX / "input_policy/entry.S", "-o", exe], check=True)
        if subprocess.run(["qemu-ppc" if ppc else "qemu-i386", exe]).returncode:
            raise Failure("bulk wire vector mismatch")


if __name__ == "__main__":
    main(lambda config: None, verify)
