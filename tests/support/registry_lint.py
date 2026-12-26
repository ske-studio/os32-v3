"""Registry declarations that CI would only reject after running a bundle. Called by `ci lint`, never by load():
mutated trees must still load."""
import ast
import os
from pathlib import Path
import re
import subprocess
import sys

WORKFLOW = ".github/workflows/restructure-check-bundle.yml"
# Written by the build, or by the check itself in its <config>/ directory (7450/boot-serial.log).
GENERATED = re.compile(r"build/(out|sdk(-ppc)?)/|\d+/")
MODULES = {"markdown-it-py": "markdown_it", "PyYAML": "yaml"}


def mutation_targets(root, rows):
    """Each `old` text must occur exactly once in its target."""
    errors, texts = [], {}
    for row in rows:
        for mutation in row["mutations"]:
            path = mutation.get("replace")
            if path is None or GENERATED.match(path):
                continue
            if path.startswith("os32-userland/") and not (root / "os32-userland/Makefile").is_file():
                continue
            if path not in texts:
                target = root / path
                texts[path] = target.read_text(errors="replace") if target.is_file() else ""
            if (count := texts[path].count(mutation["old"])) != 1:
                errors.append(f"{row['id']}/{mutation['id']}: mutation text occurs {count} times in {path}")
    if errors:
        raise ValueError("\n".join(errors))


def machine_includes(root):
    """A build rule added since the base must not name one machine in -I: shared sources would see it on every other
    machine. Rules whose own targets are that machine's files (.../sys/platform/%.o:) may."""
    base = os.getenv("OS32_CI_BASE") or "origin/main"
    try:
        base = subprocess.check_output(["git", "merge-base", base, "HEAD"], cwd=root, text=True,
                                       stderr=subprocess.DEVNULL).strip()
        diff = subprocess.check_output(["git", "diff", "--no-renames", "-U0", base, "--", "Makefile", "*.mk"],
                                       cwd=root, text=True)
    except subprocess.CalledProcessError:
        return  # a shallow checkout has no base; the push tool runs the full checks
    names = "|".join(re.escape(path.name) for kind in ("platform", "arch")
                     for path in (root / "sys" / kind).iterdir() if path.is_dir())
    named = re.compile(rf"-I\S*sys/(?:(?:platform|arch)/(?:{names})\b|platform/\$\(PLATFORM\))")
    path, errors = "", []
    for line in diff.splitlines():
        if line.startswith("+++ "):
            path = line[6:]
        elif line.startswith("+") and (found := named.search(line)):
            text = line[1:]
            if not text.lstrip().startswith("#") and not re.match(r"[^\t:]*sys/(?:platform|arch)/[^:]*:", text):
                errors.append(f"{path}: {found[0]} names a machine; use $(INC_MACHINE) / $(INC_CPU), or give it only "
                              f"to targets under sys/platform/ or sys/arch/: {text.strip()[:80]}")
    if errors:
        raise ValueError("\n".join(errors))


def host_packages(root):
    lines = re.findall(r"python3 -m pip install (.+)", (root / WORKFLOW).read_text())
    if len(lines) != 1:
        raise ValueError(f"{WORKFLOW}: expected one pip line")
    return {MODULES.get(name, name) for name in lines[0].split()}


def optional(handler):
    return handler.type is None or "ImportError" in ast.dump(handler.type) or "ModuleNotFoundError" in ast.dump(handler.type)


def imports(tree):
    """Imports executed when the module loads; guarded ones and those inside functions are not."""
    pending = list(tree.body)
    while pending:
        node = pending.pop()
        if isinstance(node, (ast.FunctionDef, ast.AsyncFunctionDef, ast.Lambda)):
            continue
        if isinstance(node, (ast.Import, ast.ImportFrom)):
            yield node
        elif isinstance(node, ast.Try) and any(map(optional, node.handlers)):
            pending += [*node.handlers, *node.orelse, *node.finalbody]
        else:
            pending += ast.iter_child_nodes(node)


def names(node, folder):
    if isinstance(node, ast.Import):
        return [alias.name for alias in node.names]
    module = node.module.split(".") if node.module else []
    if node.level:
        module = [*folder.parts[:len(folder.parts) - node.level + 1], *module]
    base = ".".join(module)
    return [base, *(f"{base}.{alias.name}" for alias in node.names)]


def host_modules(root, rows):
    """Host checks run on the runner's Python: every module they load must be standard, ours, or pip-installed there."""
    allowed = host_packages(root) | set(sys.stdlib_module_names)
    loose = {}
    for top in ("tools", "tests"):
        for path in (root / top).rglob("*.py"):
            loose.setdefault(path.stem, path)
    parsed, errors = {}, []

    def resolve(name):
        path = root.joinpath(*name.split("."))
        for candidate in (path.with_suffix(".py"), path / "__init__.py"):
            if candidate.is_file():
                return candidate
        return loose.get(name) if not path.is_dir() else None

    def load(path):
        """Return (our files, foreign top-level modules) that one file loads."""
        if path not in parsed:
            ours, foreign = set(), set()
            for node in imports(ast.parse(path.read_text())):
                for name in names(node, path.parent.relative_to(root)):
                    top = name.split(".")[0]
                    if found := resolve(name):
                        ours.add(found)
                    elif top not in allowed and not (root / top).is_dir() and not resolve(top):
                        foreign.add(top)
            parsed[path] = ours, foreign
        return parsed[path]

    for row in rows:
        if "host" not in row["arch"]:
            continue
        pending, seen = [root / "tests" / row["subsystem"] / f"{row['id']}.py"], set()
        while pending:
            path = pending.pop()
            if path in seen:
                continue
            seen.add(path)
            ours, foreign = load(path)
            pending += ours
            errors += [f"{row['id']}: {path.relative_to(root)} needs {name}, absent on the host runner ({WORKFLOW})"
                       for name in sorted(foreign)]
    if errors:
        raise ValueError("\n".join(errors))
