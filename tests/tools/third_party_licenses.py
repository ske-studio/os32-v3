"""Check copyright lines against notices selected for distribution."""
from pathlib import Path
import re
import sys
import tomllib

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.documents import report
from tests.support.media import main
from tests.support.tracked import paths

from tools.ppc.install_packages import LICENSE_FILES

PPC = ("sys/arch/ppc/", "sys/platform/powermac/")
GRANT = re.compile(r"Redistribution and use|Permission to use, copy|Permission is hereby granted", re.I)
OWNER = re.compile(r"Copyright\s*(?:\(c\)|©|\d).*|©\s*\d.*", re.I)


def owners(text):
    for line in text.splitlines():
        match = OWNER.search(line)
        if match:
            # Grouped notices append their source-file mapping to the original line.
            yield match.group().split(" [Files: ", 1)[0].removesuffix("*/").strip()


def verify(config):
    available = set()
    softfloat_years = set()
    pc98_files = {}
    for manifest in ("build/core.yaml", "userland/deploy.yaml"):
        for entry in yaml.safe_load(Path(manifest).read_text())["filesystem"]["files"]:
            host = Path(entry["host"])
            if (host.parts[0] == "LICENSES" or host.name.startswith(("LICENSE", "COPYING"))) and entry.get("tags"):
                pc98_files[entry["guest"]] = host
                notices = set(owners(host.read_text(errors="replace")))
                available.update(notices)
                if host == Path("lib/softfloat/COPYING.txt"):
                    for owner in notices:
                        if "The Regents of the" in owner:
                            softfloat_years.update(re.findall(r"\b20\d{2}\b", owner))

    errors = []
    ppc_available = set()
    if LICENSE_FILES.get("/sys/licenses/powermac-bsd.txt") != Path("LICENSES/powermac-bsd.txt"):
        errors.append("PowerMac の配布原文に powermac-bsd.txt がない")
    for name in ("newlib", "rust"):
        dest = f"/sys/licenses/{name}.txt"
        for machine, files in (("PC-98", pc98_files), ("PowerMac", LICENSE_FILES)):
            if files.get(dest) != Path(f"LICENSES/{name}.txt"):
                errors.append(f"{machine} の配布原文に {name}.txt がない")
    ppc_sources = set(tomllib.loads(Path("tests/registry.config_sources.toml").read_text())
                      ["include_layers"]["powermac"])
    for host in (*LICENSE_FILES.values(), Path("lib/softfloat/COPYING.txt"),
                 Path("LICENSES/utils.txt"), Path("lib/ubase/LICENSE")):
        ppc_available.update(owners(host.read_text(errors="replace")))

    for name in sorted(paths(Path("."))):
        if not name.startswith(("sys/", "lib/", "userland/", "boot/")):
            continue
        path = Path(name)
        if path.suffix.lower() not in (".c", ".h", ".inc", ".s", ".asm", ".rs", ".cpp", ".hpp", ".ld"):
            continue
        with path.open(errors="replace") as source:
            header = source.read(16384)
        if GRANT.search(header):
            distributions = []
            if not name.startswith(PPC):
                distributions.append(("PC-98", available))
            if name.startswith(PPC) or name in ppc_sources:
                distributions.append(("PowerMac", ppc_available))
            for machine, notices in distributions:
                for owner in sorted(set(owners(header)) - notices):
                    # The release-wide COPYING.txt lists all years.
                    if (name.startswith("lib/softfloat/") and "The Regents of the" in owner
                            and set(re.findall(r"\b20\d{2}\b", owner)) <= softfloat_years):
                        continue
                    errors.append(f"{machine} {name}: 配布原文にない著作権表示 {owner}")
    report(errors)


if __name__ == "__main__":
    main(lambda config: None, verify)
