from pathlib import Path
import sys
import json
import os
import re
import subprocess
from functools import lru_cache

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra.include_layers import rule, target_wrong
from tests.support.link_symbols import data_declarations, declarations, references, symbols
from tests.support.media import Failure, main
from tests.support.product import build, commands, declared_sources, layer_inventory, private_imports, recipe_lines, recipes


def source_owner(config, inventory, source, output):
    if source in inventory.paths:
        return inventory.lookup(source)
    declaration = inventory.tables["OWN_GENERATED"].get(source)
    if not declaration:
        raise Failure(f"{config} undeclared generated input {source} -> {output}")
    return dict(kind=declaration[0], target=declaration[1], header_role=None)


def check_inputs(config, inventory, objects, links):
    selected = declared_sources(inventory, config)
    indirect = {out for out, args in commands(config) if "-r" in args}
    generated = inventory.tables["OWN_GENERATED"]
    for line in recipe_lines(config):
        if "-objcopy " not in line:
            continue
        # Expanded product recipes use literal tool, option and path words.
        if not re.fullmatch(r"[a-zA-Z0-9_./=,+@%: \t-]+", line):
            continue
        args = line.split()
        if len(args) < 3 or not Path(args[0]).name.endswith("-elf-objcopy"):
            continue
        raw, obj = args[-2:]
        declaration = generated.get(obj, [])
        if declaration[2:] != ["objcopy", raw]:
            continue
        owner = dict(zip(("kind", "target"), declaration[:2]))
        if (raw in indirect and Path(raw).is_file()
                and generated.get(raw) == [*declaration[:2], "partial_link"]
                and not target_wrong(config, owner)):
            indirect.add(obj)
    for output, inputs in links.items():
        for obj in inputs:
            if obj not in objects:
                if not Path(obj).is_file() or not (obj.endswith(".a") or obj in indirect):
                    raise Failure(f"{config} unknown direct object {obj} -> {output}")
                print(f"{config} {output} indirect input {obj}")
                continue
            source, _ = objects[obj]
            if target_wrong(config, source_owner(config, inventory, source, output)):
                raise Failure(f"{config} incompatible link input {source} -> {obj} -> {output}")
            if source not in selected:
                raise Failure(f"{config} unselected link input {source} -> {output}")
        if not Path(output).is_file():
            raise OSError(f"{config} missing final link {output}")


def verify(config):
    inventory = layer_inventory(config)
    objects, links = recipes(config)
    check_inputs(config, inventory, objects, links)
    stage = Path("build/out/check-link")
    stage.mkdir(parents=True, exist_ok=True)
    import_files = {args[args.index("--elf") + 1]: args[args.index("--metadata") + 1]
                    for _, args in commands(config) if "--elf" in args and "--metadata" in args}
    imports = {out: {row["name"] for row in json.loads(Path(path).read_text())["imports"]}
               for out, path in import_files.items() if out in links}
    private = {module: (directory, stub) for directory, stub, module in private_imports(config, inventory)}

    for module, (_, stub_source) in private.items():
        if not any(objects[obj][0] == stub_source for obj in links.get(module, ()) if obj in objects):
            raise Failure(f"{config} {module} missing private import stub {stub_source}")

    @lru_cache(None)
    def types(obj):
        return declarations(objects[obj][1], stage / "types.aux")

    @lru_cache(None)
    def data_types(obj):
        return data_declarations(objects[obj][1], config)

    @lru_cache(None)
    def assembly_declarations(provider, header):
        source, cmd = objects[provider]
        if not cmd or "-traditional-cpp" in cmd:
            # NASM has no C dialect. Use the kernel C flags of this configuration.
            source, cmd = next((src, flags) for src, flags in objects.values()
                               if src.startswith("sys/kern/") and src.endswith(".c"))
        probe = stage / "provider.c"
        probe.write_text(f'#include "{header}"\n')
        args = [str(probe) if arg == source else arg for arg in cmd]
        return declarations(args, stage / "provider.aux")

    @lru_cache(None)
    def reader_externs(obj):
        source, cmd = objects[obj]
        if not cmd or not source.endswith((".asm", ".S")):
            return {}
        args = cmd.copy()
        out = args.index("-o")
        del args[out:out + 2]
        args = [arg for arg in args if arg not in ("-P", "-MMD", "-MP", "-c")]
        expanded = subprocess.check_output([*args, "-E"], text=True)
        relocations = subprocess.check_output(["readelf", "-Wr", obj], text=True)
        referenced = {fields[4] for line in relocations.splitlines()
                      if len(fields := line.split()) >= 5 and fields[2].startswith("R_")}
        header = None
        result = {}
        for line in expanded.splitlines():
            marker = re.match(r'^# \d+ "([^"]+)"', line)
            if marker:
                header = os.path.normpath(marker[1])
                continue
            extern = re.fullmatch(r"\s*\.?extern\s+(\w+)\s*", line)
            if (extern and extern[1] in referenced and header in inventory.paths and contract(header)
                    and not target_wrong(config, inventory.lookup(header))):
                result[extern[1]] = header
        return result

    @lru_cache(None)
    def contract_types(obj, header):
        source, cmd = objects[obj]
        if "-traditional-cpp" in cmd:
            # The NASM preprocessing recipe has layout flags but no C dialect.
            out = cmd.index("-o")
            asm_flags = [a for a in cmd[1:out] if a not in
                         (source, "-traditional-cpp", "-DOS32_NASM", "-P", "-E", "-x", "c")]
            source, cmd = next((src, flags) for src, flags in objects.values()
                               if src.startswith("sys/kern/") and src.endswith(".c"))
            cmd = [*cmd, *asm_flags]
        probe = stage / "contract.c"
        probe.write_text(f'#include "{Path(header).resolve()}"\n')
        args = [str(probe) if a == source else a for a in cmd]
        args.append("-DOS32_LAYER_PROBE_CONTRACT")
        return {(name, ty) for origin, name, ty, _ in data_declarations(args, config)
                if Path(origin).resolve() == Path(header).resolve()}

    symbol_table = lru_cache(None)(symbols)

    def contract(header):
        return header in contracts or (header in inventory.paths and
                inventory.lookup(header)["header_role"] == "fixed_contract")

    errors = set()
    contracts = inventory.tables["OWN_CONTRACT"]
    for output in links:
        for name, typ in symbol_table(output).items():
            if typ in ("U", "w", "v") and name not in imports.get(output, ()) and config not in inventory.tables["OWN_OPTIONAL"].get(name, ()):
                errors.add(f"{config} {output}: unresolved {name} ({typ})")
    for output, reader, symbol, provider in references(config, links, stage):
        if reader not in objects or provider not in objects:
            continue
        definition = symbol_table(provider).get(symbol, "U")
        if definition.upper() == "U" or symbol not in symbol_table(output):
            # ld also lists referring files for absolute script symbols.
            continue
        if definition in ("w", "v"):
            continue
        r, p = objects[reader][0], objects[provider][0]
        if (inventory.tables["OWN_IMPORT_PROVIDER"].get(p) == [import_files.get(output)]
                and symbol in imports.get(output, ())):
            continue
        stub = inventory.tables["OWN_STUB"].get(p, [])
        if (definition in ("W", "V") and config not in inventory.tables["OWN_OPTIONAL"].get(symbol, ())
                and not (stub[:1] == [config] and symbol in stub[1:])):
            errors.add(f"{config} {output}: weak provider {p} for {symbol} lacks optional contract")
        violation = rule(config, source_owner(config, inventory, r, output),
                         source_owner(config, inventory, p, output))
        for module, (directory, stub_source) in private.items():
            if p != str(directory / "kdebug_import_slots.c") or symbol != "kdebug_import_slots":
                continue
            header = str(directory / "kdebug_imports.h")
            expected = ("VarDecl", f"unsigned long[{len(imports[module])}]")
            provider_types = data_types(provider)
            if (module == output and definition.upper() == "D"
                    and (header, symbol, expected, False) in provider_types
                    and (p, symbol, expected, True) in provider_types
                    and (r == stub_source or
                         (header, symbol, expected, False) in data_types(reader))):
                violation = None
            else:
                errors.add(f"{config} {output}: private slot contract {r} -> {symbol} -> {p}")
        if not violation:
            continue
        allowed = {signature for header, role, name, signature in types(reader)
                   if name == symbol and role == "C" and header in inventory.paths and
                   contract(header)}
        if allowed and any(name == symbol and role == "F" and signature in allowed
                           for _, role, name, signature in types(provider)):
            continue
        public_types = {ty for header, name, ty, _ in data_types(reader) if name == symbol and contract(header)}
        if public_types and any(name == symbol and ty in public_types and defined
                                for _, name, ty, defined in data_types(provider)):
            continue
        edge = f"{config} {output}: {r} -> {symbol} -> {p} ({violation})"
        header = reader_externs(reader).get(symbol)
        if header:
            declared = contract_types(reader, header)
            if any(name == symbol and defined and (name, ty) in declared
                   for _, name, ty, defined in data_types(provider)):
                continue
            if p.endswith((".asm", ".S")):
                provider_headers = inventory.tables["OWN_ASM_CONTRACT"].get(p, ())
                kind = ("FunctionDecl" if definition.upper() == "T" else
                        "VarDecl" if definition.upper() in "BDGRS" else None)
                if any(name == symbol and ty[0] == kind and (name, ty) in declared
                       for h in provider_headers if contract(h)
                       and not target_wrong(config, inventory.lookup(h))
                       for name, ty in contract_types(provider, h)):
                    continue
        if p.endswith((".S", ".s", ".asm")):
            headers = inventory.tables["OWN_ASM_CONTRACT"].get(p, ())
            if any(contract(header) and origin == header and name == symbol and role == "C"
                   and signature in allowed for header in headers
                   for origin, role, name, signature in assembly_declarations(provider, header)):
                continue
        errors.add(edge)
    if errors:
        raise Failure("\n".join(sorted(errors)))


def verify_metadata_scope():
    """Replay identical link edges with different mkmod metadata per output."""
    from tempfile import TemporaryDirectory
    from types import SimpleNamespace
    from unittest.mock import patch

    module = sys.modules[__name__]
    reader, stub, symbol = "ime.c", "import_stubs.S", "kprintf"
    links = {name: ["ime.o", "stub.o"] for name in ("first.elf", "second.elf")}
    edges = [(out, "ime.o", symbol, "stub.o") for out in links]
    objects = {"ime.o": (reader, []), "stub.o": (stub, [])}
    owners = {reader: dict(kind="共通実装", target="-", header_role=None),
              stub: dict(kind="デバイス固有実装", target="fep", header_role=None)}
    with TemporaryDirectory() as tmp:
        recipes = []
        for output in links:
            path = Path(tmp) / (output + ".json")
            path.write_text(json.dumps({"imports": [{"name": symbol}]}))
            recipes.append((output + ".mod", ["mkmod", "--elf", output, "--metadata", str(path)]))
        tables = {"OWN_IMPORT_PROVIDER": {stub: [str(Path(tmp) / "first.elf.json")]},
                  "OWN_CONTRACT": {}, "OWN_STUB": {}, "OWN_OPTIONAL": {}, "OWN_ASM_CONTRACT": {}}
        inventory = SimpleNamespace(paths=owners, tables=tables, lookup=owners.__getitem__)
        with patch.multiple(module, layer_inventory=lambda _: inventory,
                            recipes=lambda _: (objects, links), check_inputs=lambda *args: None,
                            commands=lambda _: recipes, private_imports=lambda *args: [],
                            references=lambda *args: edges, symbols=lambda _: {symbol: "T"}):
            try:
                verify("powermac")
            except Failure as exc:
                if str(exc) == f"powermac second.elf: {reader} -> {symbol} -> {stub} (R3)":
                    return
                raise
            raise Failure("second ELF accepted the first ELF's import provider")


def verify_crt_resolution():
    from unittest.mock import patch

    inventory = layer_inventory("powermac")
    reader = "sdk/crt/ppc/start.c"
    for definition, provider in (("W", "sdk/crt/syscalls.c"), ("T", reader), ("U", None)):
        objects = {"reader.o": (reader, [])}
        tables = {"app.elf": {"open": definition}}
        edges = []
        if provider:
            objects["provider.o"] = (provider, [])
            tables["provider.o"] = {"open": definition}
            edges.append(("app.elf", "reader.o", "open", "provider.o"))
        links = {"app.elf": list(objects)}
        with patch.multiple(sys.modules[__name__], layer_inventory=lambda _: inventory,
                            recipes=lambda _: (objects, links), check_inputs=lambda *args: None,
                            commands=lambda _: [], private_imports=lambda *args: [],
                            references=lambda *args: edges, symbols=tables.__getitem__):
            try:
                verify("powermac")
            except Failure as exc:
                if provider or str(exc) != "powermac app.elf: unresolved open (U)":
                    raise
            else:
                if not provider:
                    raise Failure("accepted unresolved CRT reference")


def verify_config(config):
    verify(config)
    # Host-only scenes; run with the pc98 job, which has the cross tools this check declares.
    if config == "pc98":
        verify_metadata_scope()
        verify_crt_resolution()


if __name__ == "__main__":
    main(build, verify_config)
