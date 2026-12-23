"""Refresh the static per-configuration inputs in tests/registry.config_sources.toml."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import chdir
import difflib
import json
import os
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile
import tomllib

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))

from tests.infra.c_dialect import options
from tests.support.media import make
from tests.support.product import PPC, flags, parse_commands, parse_recipes, sqlite_directory
from tests.support.registry import GENERATED, REGISTRY, declarations, joined, validate
from tests.support.tracked import copy_inputs, paths
from tools.ownership_images import make_prerequisites, relative

SUPPLEMENTS = Path("tests/config_sources.toml")
CONFIGURATIONS = ("pc98", *PPC)
# The weekly PowerMac final-link audit is selected by the kernel and device sources
# that the regular pc98 audit does not link. Its supplements still apply.
POWERMAC_LINK_ROOT = "sys/"
GFX_SOURCES = ("sys/hal/gfx/", "sys/dev/video/", "sys/platform/pc98/video/")


def closure(graph, roots, leaves=()):
    pending = list(roots)
    seen = set()
    while pending:
        path = pending.pop()
        if path not in seen:
            seen.add(path)
            if path not in leaves:
                pending.extend(graph.get(path, ()))
    return seen


def expand(config, goals):
    root = Path.cwd()
    sqlite_directory(config, root)
    output = subprocess.check_output(
        ["make", "-j1", "--trace", "-Bnp", *flags(config), *goals], text=True,
        env={**os.environ, "LC_ALL": "C"},
    ).replace("\\\n", " ")
    graph = make_prerequisites(root, output)
    if not graph:
        raise OSError(f"{config}: missing Make prerequisites for {' '.join(goals)}")
    lines = []
    database = False
    for line in output.splitlines():
        if line.startswith("# GNU Make "):
            database = True
        elif line.startswith("# Finished Make data base"):
            database = False
        elif not database:
            lines.append(line)
    commands = list(parse_commands(lines))
    for output, args in commands:
        if args[0] == "python3":
            graph[relative(root, output)].update(
                relative(root, arg) for arg in args[1:] if arg.endswith(".py") and Path(arg).is_file())
    return graph, lines, commands


def dep_paths(text):
    return set(shlex.split(text.replace("\\\n", " ").splitlines()[0].split(":", 1)[1]))


def preprocess(source, args):
    if not args or source.endswith(".s"):
        return {source}
    probe = subprocess.run([*options(args, source), "-M", "-MT", "unit", "-MF", "-", source],
                           text=True, capture_output=True)
    if probe.returncode:
        raise OSError(f"{source}: dependency preprocessing failed\n{probe.stderr}")
    return dep_paths(probe.stdout) | {source}


def nasm_inputs(cpp, intermediate, args):
    Path(intermediate).parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(cpp, check=True)
    out = args.index("-o")
    return dep_paths(subprocess.check_output([*args[:out], *args[out + 2:], "-M"], text=True))


def prepare(config, graph, objects, lines):
    # Materialize the generated preprocessing inputs. This includes stamp
    # rules that produce several files and headers derived from built images.
    def build_targets(targets):
        cache = sqlite_directory(config, Path.cwd())
        copied = {p for p in targets if cache and Path(p).is_relative_to(cache[0])}
        if copied:
            make(*flags(config), f"KB_OUT={cache[0]}", f"KB_BODY_OUT={cache[0]}", *sorted(copied))
        if targets - copied:
            make(*flags(config), *sorted(targets - copied))

    generated = closure(graph, objects)
    targets = {p for p in generated if p.startswith("build/out/") and
               (Path(p).suffix in (".h", ".inc", ".c", ".S") or p.endswith("/gen/stamp"))}
    build_targets(targets)
    # Some recursive compile recipes emit their assembly source by redirecting
    # a generator's stdout. Run that command without building the object.
    missing = {source for source, _ in objects.values() if not Path(source).is_file()}
    for line in lines:
        if " > " not in line:
            continue
        command, target = line.rsplit(" > ", 1)
        if target in missing:
            path = Path(target)
            path.parent.mkdir(parents=True, exist_ok=True)
            with path.open("w") as output:
                subprocess.run(shlex.split(command), stdout=output, check=True)
            missing.remove(target)
    build_targets({obj for obj, (source, _) in objects.items() if not Path(source).is_file()})


def cargo_inputs(config, archives, lines):
    target = None
    rust_archives = set()
    inputs = set()
    for line in lines:
        trace = re.match(r"^.+?:\d+: (?:update target|target) '([^']+)'", line)
        if trace:
            target = trace[1]
        elif target in archives and re.search(r"\bcargo (?:build|rustc) ", line):
            rust_archives.add(target)
            args = shlex.split(line)
            directory = Path(args[1]) if args[0] == "cd" else Path(".")
            manifest = (directory / args[args.index("--manifest-path") + 1]
                        if "--manifest-path" in args else directory / "Cargo.toml")
            inputs.update((str(manifest), str(manifest.with_name("Cargo.lock"))))
            for parent in (directory, *directory.parents):
                inputs.update(str(parent / p) for p in (".cargo/config.toml", "rust-toolchain.toml"))
            inputs.update(arg.removeprefix("RUSTC_WRAPPER=") for arg in args if arg.startswith("RUSTC_WRAPPER="))
            inputs.update(p.as_posix() for p in Path("sdk/rust").glob(Path(target).parents[1].name + ".json"))
    if rust_archives:
        # The Cargo dep-info beside each archive includes active Rust modules,
        # build scripts, local dependencies and include! inputs.
        make(*flags(config), *sorted(rust_archives))
        for archive in sorted(rust_archives):
            deps = dep_paths(Path(archive).with_suffix(".d").read_text())
            inputs.update(deps)
            root = Path.cwd()
            for dep in deps:
                path = Path(relative(root, dep))
                if path.parts[0] == "..":
                    continue
                manifest = next((p / "Cargo.toml" for p in path.parents if (p / "Cargo.toml").is_file()), None)
                if manifest:
                    inputs.add(str(manifest))
    return inputs


def recipe_goals(config):
    return {
        "include_layers": (("kernel", "userland/shell.elf", "userland/sh.elf") if config == "pc98" else ("kernel",)),
        "link_layers": ("kernel",),
        "c_dialect": ("all",),
        "ring3_instructions": ("programs",),
        "gfx_provider_boundary": ("kernel",),
    }


def recipe_inputs(config, wanted, tracked):
    goals = recipe_goals(config)
    result = {name: set() for name in wanted}
    jobs = {}
    root = Path.cwd()
    plans = {targets: expand(config, targets)
             for targets in dict.fromkeys(goals[name] for name in goals if name in wanted)}
    for targets, (graph, lines, commands) in plans.items():
        nasm = {}
        objects, links = parse_recipes(config, commands, nasm)
        artifacts = {p for p in graph if Path(p).suffix.lower() in
                     (".o", ".a", ".elf", ".raw", ".bin", ".mod", ".lz4", ".iso", ".img", ".shlib")}
        if any(name != "link_layers" and goals.get(name) == targets for name in wanted):
            prepare(config, graph, objects, lines)
        for name in goals:
            if name not in wanted or goals[name] != targets:
                continue
            inputs = result[name]
            units = set(objects)
            if name == "link_layers":
                linked = {relative(root, p) for group in links.values() for p in group}
                units &= linked
                inputs.update(linked - objects.keys())
                for output, args in commands:
                    if output in links:
                        scripts = {arg.removeprefix("-Wl,-T,") for arg in args if arg.startswith("-Wl,-T,")}
                        if "-T" in args:
                            scripts.add(args[args.index("-T") + 1])
                        inputs.update(closure(graph, scripts, tracked))
                    if "--elf" in args and "--metadata" in args and args[args.index("--elf") + 1] in links:
                        inputs.update(closure(graph, [args[args.index("--metadata") + 1]], tracked))
            elif name == "ring3_instructions":
                inputs.update(closure(graph, targets))
                archives = {p for group in links.values() for p in group if p.endswith(".a")}
                inputs.update(cargo_inputs(config, archives, lines))
            elif name == "c_dialect":
                units = {obj for obj in units if objects[obj][0].endswith(".c")}
            elif name == "gfx_provider_boundary":
                units = {obj for obj in units if objects[obj][0].startswith(GFX_SOURCES)}
            for obj in sorted(units):
                source, args = objects[obj]
                inputs.add(source)
                if name in ("include_layers", "c_dialect", "ring3_instructions", "gfx_provider_boundary"):
                    command = source, tuple(args)
                    jobs.setdefault(command, []).append(inputs)
                    if name == "include_layers" and obj in nasm:
                        inputs.update(nasm_inputs(args, *nasm[obj]))
                # Follow generators to their inputs. A header derived from a
                # built image adds the generator, while each check retains
                # its own compilation or final-link scope.
                generated = {source}
                if source.startswith("build/out/") and source not in graph:
                    generated.update(graph.get(obj, ()))
                if name != "link_layers":
                    generated.update(p for p in graph.get(obj, ()) if p.startswith("build/out/") and
                                     not p.endswith((".o", ".a")))
                inputs.update(closure(graph, generated, tracked if name == "link_layers" else artifacts))
    with ThreadPoolExecutor(max_workers=6) as pool:
        observed = pool.map(lambda job: preprocess(*job), jobs)
        for deps, readers in zip(observed, jobs.values()):
            for inputs in readers:
                inputs.update(deps)
    return {name: {relative(root, p) for p in inputs} for name, inputs in result.items()}


def regenerate(root, text, only):
    rows = {row["id"]: row for row in declarations(text) if "config_sources" in row}
    supplements = tomllib.loads((root / SUPPLEMENTS).read_text())
    unknown = supplements.keys() - rows.keys()
    missing = rows.keys() - recipe_goals("pc98").keys() - supplements.keys()
    if unknown or missing:
        raise ValueError(f"{SUPPLEMENTS}: unknown {sorted(unknown)}, missing {sorted(missing)}")
    generated = {name: {} for name in rows}
    if only:
        try:
            existing = validate(joined(text, (root / GENERATED).read_text()))
        except (OSError, ValueError, TypeError, KeyError) as exc:
            raise ValueError(f"{exc}: regenerate without --config") from exc
        generated = {row["id"]: row["config_sources"] for row in existing if "config_sources" in row}
    indexed = paths(root)
    tracked = {p for p in indexed if (root / p).is_file() and not (root / p).is_symlink()}
    for config in CONFIGURATIONS:
        if only and config not in only:
            continue
        active = {
            name for name in generated if any(config in values for values in rows[name]["arch"].values())
        }
        if not active:
            continue
        with tempfile.TemporaryDirectory() as temp:
            stage = Path(temp)
            copy_inputs(root, stage, indexed)
            with chdir(stage):
                observed = recipe_inputs(config, active, tracked)
        for name in sorted(active):
            if (name, config) == ("link_layers", "powermac"):
                regular = set(generated[name]["pc98"])
                observed[name] = {p for p in observed[name] if p.startswith(POWERMAC_LINK_ROOT)
                                  and not p.endswith(".mk") and p not in regular}
            extra = supplements.get(name, {})
            entries = set(extra.get("common", ())) | set(extra.get(config, ()))
            if config != "pc98":
                entries.update(extra.get("ppc", ()))
            for path in entries:
                if path in tracked:
                    observed[name].add(path)
                else:
                    children = {p for p in tracked if p.startswith(path + "/")}
                    if not children:
                        raise ValueError(f"{SUPPLEMENTS}: {name}/{config}: missing input {path}")
                    observed[name].update(children)
            generated[name][config] = sorted(observed[name] & tracked)
            print(f"{name}/{config}: {len(generated[name][config])} inputs", file=sys.stderr)

    lines = ["# Generated by python3 -B -m tools.ci.config_sources. Do not edit."]
    for name, configs in sorted(generated.items()):
        lines.extend(("", f"[{name}]"))
        for config in CONFIGURATIONS:
            if config in configs:
                lines.append(f"{config} = [")
                lines.extend(f"  {json.dumps(path)}," for path in configs[config])
                lines.append("]")
    output = "\n".join(lines) + "\n"
    validate(joined(text, output))
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report a stale declaration without writing it")
    parser.add_argument("--config", choices=CONFIGURATIONS, action="append",
                        help="limit the refresh to the specified configuration (repeatable)")
    args = parser.parse_args()
    target = ROOT / GENERATED
    after = regenerate(ROOT, (ROOT / REGISTRY).read_text(), args.config).encode()
    if args.check:
        before = target.read_bytes() if target.exists() else b""
        if before != after:
            sys.stdout.buffer.writelines(difflib.diff_bytes(
                difflib.unified_diff, before.splitlines(True), after.splitlines(True),
                fromfile=GENERATED.encode(), tofile=b"regenerated"))
            print("stale config_sources")
            return 1
    else:
        with tempfile.TemporaryDirectory(dir=target.parent) as folder:
            pending = Path(folder) / target.name
            pending.write_bytes(after)
            pending.replace(target)
    return 0


if __name__ == "__main__":
    sys.exit(main())
