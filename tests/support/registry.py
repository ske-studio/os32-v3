"""Read and validate the candidate's declarative check registry."""
import ast
from pathlib import Path
import re
import tomllib

BUNDLE_SECONDS = 900
FIELDS = set("id spec subsystem level sources environment arch needs expect limits gates mutations".split())
OWNERS = set("kern hal arch platform dev gfx sound input fs net kapi boot lib sdk userland tools integration system infra".split())
# checks-host (restructure-build.yml → restructure-check-bundle.yml) uses runner Python + pip PyYAML (see ci.prerequisites).
HOST_ENVIRONMENTS = ("python", "python-yaml")
ENVIRONMENTS = {"qemu-ppc", "qemu-ppc-net", *HOST_ENVIRONMENTS, "linux-x86-cross", "linux-ppc-cross", "linux-cross"}


def demand(condition, message):
    if not condition:
        raise ValueError(message)


def string(value):
    return isinstance(value, str) and bool(value.strip())


def identifier(name):
    return string(name) and re.fullmatch("[a-z0-9_]+", name)


def strings(values, empty=False):
    return isinstance(values, list) and (empty or values) and all(map(string, values)) and len(set(values)) == len(values)


def config_component(name):
    return string(name) and name not in (".", "..") and "/" not in name and "\\" not in name and "\0" not in name


def relative(name):
    return string(name) and not Path(name).is_absolute() and ".." not in Path(name).parts and name == str(Path(name))


def validate(checks, root=None):
    ids, mutation_ids = set(), set()
    demand(isinstance(checks, list) and checks, "expected [[check]]")
    for row in checks:
        demand(isinstance(row, dict), "invalid check")
        missing = FIELDS - row.keys()
        demand(not missing, "missing field " + ", ".join(sorted(missing)))
        demand(row.keys() <= FIELDS | {"pc98_distribution", "deferred", "x86_seconds", "ppc_seconds", "weekly_only", "config_sources", "parallel_mutations"}, "unexpected field")
        name = row["id"]
        demand(identifier(name) and name not in ids, f"invalid or duplicate id {name}")
        ids.add(name)
        owner = row["subsystem"]
        demand(string(owner) and owner in OWNERS, "invalid subsystem")
        demand(root is None or (root / "tests" / owner / f"{name}.py").is_file(), f"missing body {name}")
        for field in ("environment", "level", "expect", "limits"):
            demand(string(row[field]), f"invalid {field}")
        env = row["environment"]
        demand(env in ENVIRONMENTS, "unknown environment")
        if root is not None and env in HOST_ENVIRONMENTS:
            body = (root / "tests" / owner / f"{name}.py").read_text()
            # Match command arguments, since fixtures also use qemu-ppc as an environment name.
            demand(not re.search(r"""(?:\[|\b(?:run|Popen|check_output|check_call|call)\(\s*\(?|(?<!environment)=\s*\(?|\belse)\s*["']qemu-""", body),
                   f"{name}: environment {env} has no qemu; use a cross environment")
        demand(row["level"] in ("L0", "L1", "L2", "L3", "L4", "L5", "M"), "invalid level")
        for field in ("sources", "needs", "gates"):
            demand(strings(row[field], empty=field == "needs"), f"invalid {field}")
        demand(set(row["gates"]) <= {"push", "main"}, "unknown gate")
        spec = row["spec"]
        demand(isinstance(spec, dict) and spec.keys() == {"path", "section"}, "invalid spec")
        path = spec["path"]
        demand(relative(path) and path.startswith("docs/") and not path.startswith(("docs/archive/", "docs/hw/")), "invalid spec path")
        demand((root is None or (root / path).is_file()) and string(spec["section"]), "missing spec")
        arch = row["arch"]
        demand(isinstance(arch, dict) and arch and arch.keys() <= {"x86", "ppc", "host"}, "invalid arch")
        for cpu in ("x86", "ppc"):
            weights = row.get(f"{cpu}_seconds", {})
            demand(isinstance(weights, dict) and weights.keys() <= set(arch.get(cpu, ()))
                   and all(type(n) is int and 0 < n <= BUNDLE_SECONDS for n in weights.values()), f"invalid {cpu}_seconds")
        configs = set()
        for values in arch.values():
            demand(strings(values) and all(map(config_component, values)) and configs.isdisjoint(values), "invalid configs")
            configs.update(values)
        if "local" in arch.get("host", ()):
            demand(row["environment"] in HOST_ENVIRONMENTS,
                   f"{name}: host local environment {row['environment']!r} must be one of {', '.join(HOST_ENVIRONMENTS)}")
        if "pc98_distribution" in row:
            consumers = row["pc98_distribution"]
            demand(strings(consumers) and set(consumers) <= set(arch.get("x86", ())),
                   "invalid pc98_distribution")
        if "config_sources" in row:
            inputs = row["config_sources"]
            demand(isinstance(inputs, dict) and inputs.keys() == configs, f"{name}: invalid config_sources configs")
            for paths in inputs.values():
                demand(strings(paths, empty=True) and all(relative(p) and p != "."
                       and not any(ch in p for ch in "\\*?[]:\0") for p in paths), f"{name}: invalid config_sources paths")
        if "weekly_only" in row:
            demand(strings(row["weekly_only"]) and set(row["weekly_only"]) <= configs, "invalid weekly_only")
        if "parallel_mutations" in row:
            mark = row["parallel_mutations"]
            host = (mark is True and arch.keys() == {"host"}
                    and row["environment"] in ("python", "python-yaml"))
            power = (mark == "powermac" and name == "link_layers" and owner == "infra"
                     and row["environment"] == "linux-cross" and "powermac" in arch.get("ppc", [])
                     and "powermac" in row.get("weekly_only", []))
            demand(host or power, "invalid parallel_mutations")
        if "deferred" in row:
            deferral = row["deferred"]
            demand(isinstance(deferral, dict) and deferral.keys() == {"ledger", "config", "gates"},
                   "invalid deferral")
            ledger_id = deferral["ledger"]
            demand(string(ledger_id) and re.fullmatch(r"[A-Za-z0-9_-]+", ledger_id), "invalid ledger ID")
            if root is not None:
                ledger = (root / "docs/tasks/DEFERRED_TESTS.md").read_text()
                demand(re.search(r"^\| " + re.escape(ledger_id) + r" \|", ledger, re.M), "unknown ledger ID")
            conditions = deferral["config"]
            conditions = [conditions] if isinstance(conditions, str) else conditions
            demand(strings(conditions) and set(conditions) <= set(configs) and strings(deferral["gates"])
                   and set(deferral["gates"]) <= set(row["gates"]), "invalid deferral condition")
        demand(isinstance(row["mutations"], list) and row["mutations"], "missing mutations")
        for mutation in row["mutations"]:
            demand(isinstance(mutation, dict), "invalid mutation")
            common = {"id", "config", "when", "fail"}
            operations = mutation.keys() - common
            demand(common <= mutation.keys() and operations in ({"remove"}, {"append"}, {"replace", "old", "new"}), "invalid mutation fields")
            demand(all(string(v) for v in mutation.values()), "invalid mutation value")
            mid = mutation["id"]
            demand(identifier(mid) and mid not in mutation_ids, "invalid or duplicate mutation id")
            mutation_ids.add(mid)
            demand(mutation["config"] in configs and mutation["when"] == "after_build", "invalid mutation reference")
            target = next(mutation[k] for k in ("remove", "append", "replace") if k in mutation)
            demand(relative(target), "invalid mutation target")
    return checks


def exemption(row, config, gate):
    # The weekly gate measures every registration,
    # including configurations that push and main candidates leave to it (U51・12-02 のユーザー決定).
    if gate == "weekly":
        gate = "main"
    elif config in row.get("weekly_only", ()):
        return "NOT_APPLICABLE", f"gate {gate}: weekly only"
    if gate not in row["gates"]:
        return "NOT_APPLICABLE", f"gate {gate} outside registration"
    approval = row.get("deferred")
    if approval and gate in approval["gates"]:
        configs = approval["config"]
        if config not in ([configs] if isinstance(configs, str) else configs):
            return None
        return "DEFERRED", f'{approval["ledger"]}: {config} at {gate}'
    return None


REGISTRY = "tests/registry.toml"
GENERATED = "tests/registry.config_sources.toml"


def declarations(text):
    data = tomllib.loads(text)
    demand(data.keys() == {"check"}, "expected check table")
    demand(isinstance(data["check"], list), "expected [[check]]")
    for row in data["check"]:
        demand(isinstance(row, dict) and identifier(row.get("id")), "invalid check id")
        if "config_sources" in row:
            demand(row["config_sources"] is True, f"{REGISTRY}: {row['id']}: expected config_sources = true")
    return data["check"]


def joined(text, generated):
    rows = declarations(text)
    tables = tomllib.loads(generated)
    expected = {row["id"] for row in rows if "config_sources" in row}
    demand(tables.keys() == expected, f"{GENERATED}: unexpected or missing IDs {sorted(expected ^ tables.keys())}")
    for row in rows:
        if "config_sources" in row:
            row["config_sources"] = tables[row["id"]]
    return rows


def legacy_codes(root, rows, update=False):
    path = root / "tests/legacy_codes.toml"
    counts = {}
    for row in rows:
        name = row["id"]
        count = sum(bool(re.search(r"\w+[\s=]\d+\Z", m["fail"])) for m in row["mutations"])
        if row["subsystem"] != "infra":
            body = root / "tests" / row["subsystem"] / f"{name}.py"
            for node in ast.walk(ast.parse(body.read_text(), filename=str(body))):
                if (isinstance(node, ast.Dict)
                        and all(isinstance(k, ast.Constant) and type(k.value) is int for k in node.keys)
                        and all(isinstance(v, ast.JoinedStr) or
                                isinstance(v, ast.Constant) and isinstance(v.value, str) for v in node.values)):
                    count += len(node.keys)
        if count:
            counts[name] = count
    if update:
        path.write_text("".join(f"{name} = {counts[name]}\n" for name in sorted(counts)))
        return
    expected = tomllib.loads(path.read_text())
    for name in sorted(counts.keys() | expected.keys()):
        actual = counts.get(name, 0)
        if actual != expected.get(name):
            advice = "番号を増やさず名前で書く" if actual > expected.get(name, 0) else "一覧も減らす"
            raise ValueError(f"{name}: {advice} (tests/legacy_codes.toml {expected.get(name, 0)} → {actual})")


def load(root):
    try:
        rows = joined((root / REGISTRY).read_text(), (root / GENERATED).read_text())
        check_inventory(rows, root)
        return validate(rows, root)
    except (OSError, ValueError, TypeError, KeyError, AttributeError) as exc:
        raise ValueError(f"{REGISTRY} + {GENERATED}: {exc}") from exc


# Entrypoint and its isolated runner tests, which are not check bodies.
INFRASTRUCTURE = {"tests/infra/ci.py", "tests/infra/test_hostdrv_archive.py",
                  "tests/infra/test_prerequisites.py"}


def check_inventory(rows, root):
    from tests.support.tracked import paths

    tracked = paths(root)
    bodies = {p for p in tracked if len(Path(p).parts) == 3 and
              Path(p).parts[:1] == ("tests",) and Path(p).parts[1] in OWNERS and
              p.endswith(".py") and Path(p).name != "__init__.py"} - INFRASTRUCTURE
    registered = set()
    ids = set()
    errors = []
    sections = {}
    for row in rows:
        name, owner = row["id"], row["subsystem"]
        path = f"tests/{owner}/{name}.py"
        if name in ids:
            errors.append(f"duplicate id {name} at {path}")
        if path in registered:
            errors.append(f"duplicate registration {path}")
        ids.add(name)
        registered.add(path)
        if path not in bodies or not (root / path).is_file():
            errors.append(f"missing body {path}")
        spec = row["spec"]
        doc = spec["path"]
        if doc not in tracked or not doc.startswith("docs/") or doc.startswith(("docs/archive/", "docs/hw/")):
            errors.append(f"{path}: invalid specification {doc}")
            continue
        from tests.support.documents import headings_in
        if doc not in sections:
            sections[doc] = headings_in(root / doc)
        if sections[doc].count(spec["section"]) != 1:
            errors.append(f"{path}: missing or duplicate section {doc} {spec['section']}")
    errors.extend(f"unregistered body {p}" for p in bodies - registered)
    demand(not errors, "\n".join(sorted(errors)))
