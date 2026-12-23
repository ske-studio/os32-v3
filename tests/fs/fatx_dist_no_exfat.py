"""Check both default module binaries and distribution inputs."""
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, OUT, PPC_MAKE, main, make


def module(config):
    return (OUT if config == "pc98" else OUT / "ppc-powermac") / "fatx.mod"


def build(config):
    make(*([] if config == "pc98" else PPC_MAKE), str(module(config)))


def verify(config):
    data = module(config).read_bytes()
    defaults = re.findall(r"^FEATURE_EXFAT\s*\?=\s*(\S+)", Path("build/select.mk").read_text(), re.M)
    if not data or b"EXFAT   " in data or defaults != ["0"]:
        raise Failure("exFAT in distribution module")
    for path in (Path("build/core.yaml"), Path("build/packages.yaml"),
                 Path("build/ppc-install-boot.mk"), Path("build/targets/ppc-powermac.mk"),
                 *Path(".github").rglob("*.yml"), *Path(".github").rglob("*.yaml")):
        if re.search(r"""FEATURE_EXFAT\s*[:?]?[:=]\s*['"]?1\b""", path.read_text()):
            raise Failure(f"exFAT enabled by {path}")


if __name__ == "__main__":
    main(build, verify)
