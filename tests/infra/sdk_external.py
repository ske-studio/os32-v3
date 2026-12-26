"""Compare an isolated SDK build with the shipped command."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main, make
from tests.support.product import flags


def command(config):
    return Path("userland/diag" if config == "pc98" else "build/out/ppc-user/diag")


def build(config):
    make(*flags(config), "sdk", str(command(config) / "hello.bin"))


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
        for name in ("hello.elf", "hello.bin"):
            if (root / name).read_bytes() != (command(config) / name).read_bytes():
                raise Failure(f"external {name} differs")


if __name__ == "__main__":
    main(build, verify)
