"""Read the compiler and final link invocations selected by the product Makefiles."""
from pathlib import Path
import shlex
import subprocess

from tools.ownership import Inventory
from tests.support.media import Failure, PPC, PPC_MAKE, make


TARGETS = {"pc98": ("x86", "pc98"), "pcat": ("x86", "pcat"),
           **{name: ("ppc", "powermac") for name in PPC}}
CLANG_TARGET = {"x86": "i386-unknown-linux-gnu", "ppc": "powerpc-none-elf"}


def product_target(config):
    if config == "pcat" or config not in TARGETS:
        raise Failure(f"unsupported product {config}")
    return TARGETS[config]


def flags(config):
    _, machine = product_target(config)
    if machine == "pc98":
        return []
    if machine == "powermac":
        return [*PPC_MAKE, *PPC[config][0]]
    raise Failure(f"unsupported machine {machine}")


def build(config):
    make(*flags(config), "kernel")


def sqlite_directory(config, root, *, make_args=()):
    if product_target(config)[1] != "powermac":
        return None
    values = make_values(config, ["KB_OUT", "KB_BODY_OUT"], root, make_args=make_args)
    if not values["KB_BODY_OUT"] or values["KB_BODY_OUT"] == values["KB_OUT"]:
        return None
    cache, output = (Path(next(iter(values[key]))) for key in ("KB_BODY_OUT", "KB_OUT"))
    if not (root / cache).resolve().is_relative_to((root / "build/out").resolve()):
        raise OSError(f"{config}: unexpected SQLite body directory {cache}")
    # GNU Make executes the recursive flock even with -n. It needs the
    # directory that the preceding, printed mkdir recipe would create.
    (root / cache).mkdir(parents=True, exist_ok=True)
    return cache, output


def recipe_lines(config, goals=("kernel",)):
    """PPC Make expansion creates the SQLite cache directory and flock lock in the worktree."""
    sqlite_directory(config, Path.cwd())
    proc = subprocess.run(["make", "-j1", "-Bn", *flags(config), *goals], capture_output=True, text=True)
    if proc.returncode:
        raise OSError(f"{config} Make expansion: {proc.stderr}")
    return proc.stdout.replace("\\\n", " ").splitlines()


def commands(config, goals=("kernel",)):
    yield from parse_commands(recipe_lines(config, goals))


def parse_commands(lines):
    for line in lines:
        if "-o " not in line:
            continue
        args = shlex.split(line)
        if "-o" not in args:
            continue
        output = args[args.index("-o") + 1]
        yield output, args


def recipes(config, goals=("kernel",), nasm=None):
    return parse_recipes(config, commands(config, goals), nasm)


def parse_recipes(config, build_commands, nasm=None):
    objects, links, preprocessed = {}, {}, {}
    for output, args in build_commands:
        compiler = next((i for i, arg in enumerate(args) if arg.endswith("-elf-gcc")), None)
        if "-traditional-cpp" in args:
            inputs = [a for a in args if a.endswith(".asm") and a != output]
            if len(inputs) == 1:
                preprocessed[output] = inputs[0], args[compiler:]
        if compiler is not None and "-c" in args:
            sources = [x for x in args if x.endswith((".c", ".S", ".s"))]
            if len(sources) == 1:
                objects[output] = (sources[0], args[compiler:])
        elif Path(args[0]).name == "nasm" and "-f" in args:
            sources = [x for x in args if x.endswith(".asm")]
            if sources:
                if nasm is not None and sources[0] in preprocessed:
                    nasm[output] = sources[0], args
                objects[output] = preprocessed.get(sources[0], (sources[0], []))
        elif output.lower().endswith(".elf") and "-r" not in args:
            links[output] = [x for x in args if x.endswith((".o", ".a"))]
    if not objects or not links:
        raise OSError(f"{config}: missing compiler or link evidence")
    return objects, links


def make_values(config, names, root=None, *, make_args=()):
    """Query the product's selected owner sets before ordering and linking."""
    if not all(name.isidentifier() and name.isupper() for name in names):
        raise ValueError(f"invalid Make variable {names}")
    recipe = "ownership-query:\n\t@" + "".join("$(info OWN " + name + " $(" + name + "))"
                                               for name in names) + "true\n"
    proc = subprocess.run(["make", "--no-print-directory", "-s", *flags(config), *make_args,
                           "-f", "Makefile", "-f", "-", "ownership-query"],
                          input=recipe, cwd=root, capture_output=True, text=True)
    if proc.returncode:
        raise OSError(f"{config}: cannot expand owner sets: {proc.stderr}")
    values = {}
    for line in proc.stdout.splitlines():
        if line.startswith("OWN "):
            _, name, *items = line.split()
            values[name] = set(items)
    if set(values) != set(names):
        raise OSError(f"{config}: incomplete owner sets")
    return values


def layer_inventory(config):
    inventory = Inventory(Path.cwd())
    tables = {"MOD_OWN_GENERATED": "OWN_GENERATED",
              "MOD_OWN_IMPORT_PROVIDER": "OWN_IMPORT_PROVIDER"}
    if product_target(config)[1] == "powermac":
        tables["KB_GENERATED_OWNERS"] = "OWN_GENERATED"
    for variable, declarations in make_values(config, list(tables)).items():
        for declaration in declarations:
            path, *owner = declaration.split("|")
            existing = inventory.tables[tables[variable]].setdefault(path, owner)
            if existing != owner:
                raise Failure(f"{config} conflicting {tables[variable]} {path}: {existing} / {owner}")
    return inventory


def declared_sources(inventory, config):
    explicit = {name for name, configs in inventory.tables["OWN_COMPILE"].items() if config in configs}
    groups = [name for name, configs in inventory.tables["OWN_COMPILE_SET"].items() if config in configs]
    for entries in make_values(config, groups).values():
        explicit.update(entries)
    return explicit


def source_key(source, cache):
    # A cache hit changes the physical directory of generated sources only.
    path = Path(source)
    if cache and path.is_relative_to(cache[0]):
        return str(cache[1] / path.relative_to(cache[0]))
    return source


def private_imports(config, inventory):
    """Pair the generator outputs with the ELF packaged using their metadata."""
    generated = {}
    components = {}
    for line in recipe_lines(config):
        if not any(tool in line for tool in ("tools/gen_kdebug_imports.py ", "tools/mkmod.py ")):
            continue
        args = shlex.split(line)
        if args[:2] == ["python3", "tools/gen_kdebug_imports.py"] and "--stub" in args:
            directory = Path(args[args.index("--out-dir") + 1])
            generated[str(directory / "kdebug_imports.json")] = (
                directory, args[args.index("--stub") + 1])
        if args[:2] == ["python3", "tools/mkmod.py"] and "--elf" in args:
            metadata = args[args.index("--metadata") + 1]
            components.setdefault(metadata, set()).add(args[args.index("--elf") + 1])
    contracts = []
    for header, (metadata,) in inventory.tables["OWN_PRIVATE_IMPORT"].items():
        if metadata not in components:
            continue
        if metadata not in generated:
            raise OSError(f"{config} missing import generator for {metadata}")
        directory, stub = generated[metadata]
        if str(directory / "kdebug_import_macros.h") != header:
            raise OSError(f"{config} import generator does not provide {header}")
        if len(components[metadata]) != 1:
            raise OSError(f"{config} ambiguous private import component for {metadata}")
        contracts.append((directory, stub, next(iter(components[metadata]))))
    return contracts
