"""Check copyright lines against notices selected for distribution."""
from pathlib import Path
import re
import sys

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.documents import report
from tests.support.media import main
from tests.support.tracked import paths

# PowerMac は別の段。配備表に powermac-bsd.txt を加えたらこの行を空にする。
DEFERRED = ("sys/arch/ppc/", "sys/platform/powermac/")
GRANT = re.compile(r"Redistribution and use|Permission to use, copy|Permission is hereby granted", re.I)
OWNER = re.compile(r"Copyright\s*(?:\(c\)|©|\d).*|©\s*\d.*", re.I)


def owners(text):
    for line in text.splitlines():
        match = OWNER.search(line)
        if match:
            yield match.group().removesuffix("*/").strip()


def verify(config):
    available = set()
    for manifest in ("build/core.yaml", "userland/deploy.yaml"):
        for entry in yaml.safe_load(Path(manifest).read_text())["filesystem"]["files"]:
            host = Path(entry["host"])
            if (host.parts[0] == "LICENSES" or host.name.startswith(("LICENSE", "COPYING"))
                    or host.suffix == ".LICENSE") and entry.get("tags"):
                available.update(owners(host.read_text(errors="replace")))

    errors = []
    for name in sorted(paths(Path("."))):
        if not name.startswith(("sys/", "lib/", "userland/", "boot/")) or name.startswith(DEFERRED):
            continue
        path = Path(name)
        if path.suffix.lower() not in (".c", ".h", ".inc", ".s", ".asm", ".rs", ".cpp", ".hpp"):
            continue
        with path.open(errors="replace") as source:
            header = source.read(16384)
        if GRANT.search(header):
            for owner in sorted(set(owners(header)) - available):
                errors.append(f"{name}: 配布原文にない著作権表示 {owner}")
    report(errors)


if __name__ == "__main__":
    main(lambda config: None, verify)
