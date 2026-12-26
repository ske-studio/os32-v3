"""Validate the command built with the isolated SDK."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make
from tests.support.product import flags


sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "sdk"))
import os32x_hdr as hdr


def build(config):
    make(*flags(config), "sdk")


def verify(config):
    pc98 = config == "pc98"
    sdk = Path("build/sdk" if pc98 else "build/sdk-ppc")
    target = "x86-pc98" if pc98 else "ppc-powermac"
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(sdk, root / sdk.name)
        for name in ("Makefile", "hello.c"):
            shutil.copy(root / sdk.name / "example/console" / name, root)
        args = ["make", f"OS32_SDK={root / sdk.name}", f"OS32_TARGET={target}"]
        if not pc98:
            cross = os.environ.get("PPC_CROSS_DIR", Path.home() / "opt/cross-ppc")
            args.append(f"PPC_CROSS_DIR={cross}")
        subprocess.run(args, cwd=root, check=True)
        elf = (root / "hello.elf").read_bytes()
        # ELF32, EI_DATA and e_machine (EM_386 or EM_PPC).
        ident, machine = (1, b"\x03\x00") if pc98 else (2, b"\x00\x14")
        if elf[:5] != b"\x7fELF\x01" or elf[5:6] != bytes([ident]) or elf[18:20] != machine:
            raise Failure("wrong external ELF target")
        blob = (root / "hello.bin").read_bytes()
        try:
            h = hdr.parse_header(blob)
        except hdr.HeaderError as exc:
            raise Failure("invalid external OS32X header") from exc
        if (h["magic"] != hdr.OS32X_MAGIC or h["version"] != hdr.OS32X_HDR_VERSION
                or h["header_size"] != hdr.OS32X_HDR_SIZE or not h["text_size"]
                or h["header_size"] + h["text_size"] != len(blob)):
            raise Failure("invalid external OS32X header")


if __name__ == "__main__":
    main(build, verify)
