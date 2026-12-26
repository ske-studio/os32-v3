from pathlib import Path
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.registry import FIELDS, joined, legacy_codes, load, validate
from tests.support.registry_lint import WORKFLOW, host_modules, mutation_targets
from tests.support.media import Failure, main


def build(config):
    load(Path.cwd())


def verify_configs(root, row):
    for config in ("..", ".", "nested/config", "nested\\config", ""):
        candidate = dict(row, arch={"host": [config]}, mutations=[
            dict(mutation, config=config) for mutation in row["mutations"]])
        candidate.pop("ppc_seconds", None)
        candidate.pop("x86_seconds", None)
        try:
            validate([candidate], root)
        except ValueError as exc:
            if str(exc) == "invalid configs":
                continue
        raise Failure("unsafe configuration accepted")


def rejects(function, rows, text):
    with tempfile.TemporaryDirectory() as folder:
        root = Path(folder)
        for path, body in {WORKFLOW: "- run: python3 -m pip install PyYAML\n", "tools/deep.py": "import numpy\n",
                           "tests/infra/direct.py": "import yaml, tools.deep\n",
                           "tests/infra/guarded.py": "try:\n    import numpy\nexcept ImportError:\n    numpy = None\n",
                           "twice.c": "a a"}.items():
            (root / path).parent.mkdir(parents=True, exist_ok=True)
            (root / path).write_text(body)
        try:
            function(root, rows)
        except ValueError as exc:
            return text in str(exc)
        return False


def verify_lint():
    def row(name, old="a", path="twice.c"):
        return dict(id=name, subsystem="infra", arch={"host": ["local"]},
                    mutations=[dict(id="m", replace=path, old=old)])
    if not (rejects(mutation_targets, [row("x")], "x/m: mutation text occurs 2 times in twice.c")
            and rejects(mutation_targets, [row("x", path="gone.c")], "occurs 0 times in gone.c")
            and not rejects(mutation_targets, [row("x", "a a"), row("y", path="build/out/later.c")], "")):
        raise Failure("stale mutation text accepted")
    if not (rejects(host_modules, [row("direct")], "direct: tools/deep.py needs numpy")
            and not rejects(host_modules, [row("guarded")], "")):
        raise Failure("module absent on the host runner accepted")


def verify(config):
    root = Path.cwd()
    verify_lint()
    rows = load(root)
    # U149: an empty gate list hides a check from every automatic run.
    manual = {row["id"] for row in rows if not row["gates"]}
    if manual != {"build_identity", "install_iso_content"}:
        raise Failure(f"unexpected manual-only checks: {sorted(manual)}")
    try:
        legacy_codes(root, rows)
    except ValueError as exc:
        raise Failure(str(exc)) from exc
    registration = '[[check]]\nid = "example"\nconfig_sources = '
    for field, table in (("true", ""), ("true", "[example]\n[extra]"),
                         ("false", ""), ("{ local = [] }", "[example]")):
        try:
            joined(registration + field, table)
        except ValueError:
            continue
        raise Failure("unexpected generated IDs or declaration accepted")
    host = next(row for row in rows if row["id"] == "registry_fields")
    media = next(row for row in rows if row["id"] == "x86_media_build")
    for invalid in ("pc98", [], [1], ["pc98", "pc98"], ["core"]):
        try:
            validate([dict(media, pc98_distribution=invalid)], root)
        except ValueError as exc:
            if str(exc) == "invalid pc98_distribution":
                continue
        raise Failure("invalid pc98_distribution accepted")
    marked = dict(host, parallel_mutations=True)
    validate([marked], root)
    link = next(row for row in rows if row["id"] == "link_layers")
    validate([dict(link, parallel_mutations="powermac")], root)
    invalid = [dict(marked, **changes) for changes in (
        dict(environment="linux-x86-cross", arch={"host": ["other"]}), dict(arch={"x86": ["local"]}),
        dict(parallel_mutations=False), dict(parallel_mutations=1))]
    invalid.extend(dict(link, parallel_mutations=value) for value in (True, "core", "pc98"))
    invalid.extend(dict(link, **changes) for changes in (
        dict(id="include_layers"), dict(weekly_only=["core"]), dict(environment="linux-x86-cross")))
    for candidate in invalid:
        try:
            validate([candidate], root)
        except ValueError as exc:
            if str(exc) == "invalid parallel_mutations":
                continue
        raise Failure("parallel_mutations outside python rows")
    row = rows[0]
    verify_configs(root, row)
    validate([dict(row, ppc_seconds={"core": 900})], root)
    for weights in ([], {"unknown": 1}, {"core": 0}, {"core": True}, {"core": 901}):
        try:
            validate([dict(row, ppc_seconds=weights)], root)
        except ValueError as exc:
            if str(exc) == "invalid ppc_seconds":
                continue
        raise Failure("invalid PPC weight accepted")
    configs = [c for values in row["arch"].values() for c in values]
    inputs = dict.fromkeys(configs, [])
    validate([dict(row, config_sources=inputs)], root)
    for paths in ("a", [1], ["a", "a"], [""], ["/a"], ["."], ["../x"], ["a/./x"],
                  ["a//x"], ["a/"], ["a\\x"], ["*.c"], ["a[1]"], ["make:all"]):
        try:
            validate([dict(row, config_sources=dict(inputs, **{configs[0]: paths}))], root)
        except ValueError as exc:
            if str(exc) == f"{row['id']}: invalid config_sources paths":
                continue
        raise Failure("invalid config_sources path accepted")
    for invalid in (None, {}, dict(inputs, unknown=[])):
        try:
            validate([dict(row, config_sources=invalid)], root)
        except ValueError as exc:
            if str(exc) == f"{row['id']}: invalid config_sources configs":
                continue
        raise Failure("invalid config_sources keys accepted")
    validate([dict(row, weekly_only=configs)], root)
    for weekly in ([], ["unknown"], "core", [1]):
        try:
            validate([dict(row, weekly_only=weekly)], root)
        except ValueError as exc:
            if str(exc) == "invalid weekly_only":
                continue
        raise Failure("invalid weekly_only accepted")
    for field in FIELDS:
        incomplete = row.copy()
        del incomplete[field]
        try:
            validate([incomplete], root)
        except ValueError as exc:
            if str(exc) == f"missing field {field}":
                continue
        raise Failure(f"missing field not rejected: {field}")


if __name__ == "__main__":
    main(build, verify)
