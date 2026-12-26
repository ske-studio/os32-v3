"""Check copyright lines against notices selected for distribution."""
from pathlib import Path
import re
import sys
import tomllib

import lz4.frame

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.documents import report
from tests.support.media import main, make
from tests.support.tracked import paths

from tools.deploy_manifests import CORE_MANIFEST_RELPATHS, load_merged

PPC = ("sys/arch/ppc/", "sys/platform/powermac/")
GRANT = re.compile(r"Redistribution and use|Permission to use, copy|Permission is hereby granted", re.I)
OWNER = re.compile(r"Copyright\s*(?:\(c\)|©|\d).*|©\s*\d.*", re.I)


def owners(text):
    for line in text.splitlines():
        match = OWNER.search(line)
        if match:
            # Grouped notices append their source-file mapping to the original line.
            yield match.group().split(" [Files: ", 1)[0].removesuffix("*/").strip()


OUT = Path("build/out/licenses")
NAMES = ("newlib", "rust", "utils", "pc98-drivers", "powermac-bsd")


def build(config):
    make(*(str(OUT / f"{name}.lz4") for name in NAMES))


def verify(config):
    errors = []
    texts = {}
    for name in NAMES:
        host = OUT / f"{name}.lz4"
        data = lz4.frame.decompress(host.read_bytes())
        if data != Path(f"LICENSES/{name}.txt").read_bytes():
            errors.append(f"{host}: 原文と不一致")
        texts[host] = data.decode(errors="replace")

    def notice(host):
        return texts[host] if host in texts else host.read_text(errors="replace")

    available = set()
    softfloat_years = set()
    pc98_files = {}

    def distributed(entry):
        host = Path(entry["host"])
        return entry.get("tags") and (host in texts or host.parts[0] == "LICENSES"
                                      or host.name.startswith(("LICENSE", "COPYING")))

    manifest = load_merged(CORE_MANIFEST_RELPATHS)
    for entry in manifest["filesystem"]["files"]:
        host = Path(entry["host"])
        if distributed(entry):
            pc98_files[entry["guest"]] = host
            notices = set(owners(notice(host)))
            available.update(notices)
            if host == Path("lib/softfloat/COPYING.txt"):
                for owner in notices:
                    if "The Regents of the" in owner:
                        softfloat_years.update(re.findall(r"\b20\d{2}\b", owner))

    if pc98_files.get("/sys/licenses/padmap/LICENSE") != Path("assets/padmap/LICENSE"):
        errors.append("PC-98 の配布原文に SDL_GameControllerDB の LICENSE がない")

    ppc_available = set()
    ppc = load_merged(CORE_MANIFEST_RELPATHS, machine="powermac")
    ppc_files = {e["guest"]: Path(e["host"]) for e in ppc["filesystem"]["files"]
                 if distributed(e)}
    for machine, files, names in (("PC-98", pc98_files, NAMES[:-1]),
                                  ("PowerMac", ppc_files, ("newlib", "rust", "powermac-bsd"))):
        for name in names:
            if files.get(f"/sys/licenses/{name}.lz4") != OUT / f"{name}.lz4":
                errors.append(f"{machine} の配布原文に {name}.lz4 がない")
    ppc_sources = set(tomllib.loads(Path("tests/registry.config_sources.toml").read_text())
                      ["include_layers"]["powermac"])
    for host in (*ppc_files.values(), Path("lib/softfloat/COPYING.txt")):
        ppc_available.update(owners(notice(host)))

    sources = paths(Path("."))
    external = Path("os32-userland")
    if (external / "Makefile").is_file():
        for path in (*external.glob("LICENSES/*.txt"), *external.glob("lib/*/LICENSE*")):
            local = path.relative_to(external)
            if local.parts[0] == "lib" and local.is_file() and path.read_bytes() != local.read_bytes():
                errors.append(f"{path}: {local} と不一致")
            for machine, notices in (("PC-98", available), ("PowerMac", ppc_available)):
                for owner in sorted(set(owners(path.read_text())) - notices):
                    errors.append(f"{machine} {path}: 配布原文にない著作権表示 {owner}")
        sources.update(str(p) for p in external.rglob("*")
                       if p.is_file() and not {".git", "out"}.intersection(p.relative_to(external).parts))
    else:
        print("NOT_APPLICABLE: external license headers require os32-userland")
    for name in sorted(sources):
        if not name.startswith(("sys/", "lib/", "userland/", "boot/", "os32-userland/")):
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
            if name.startswith(PPC) or name in ppc_sources or name.startswith("os32-userland/"):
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
    main(build, verify)
