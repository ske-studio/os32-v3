"""Select registered configurations and their distribution media for one Git diff."""
import json
import re
import yaml
from fnmatch import fnmatchcase
from pathlib import Path
from subprocess import CalledProcessError
from tests.support.registry import ALWAYS, class_owns, GENERATED, REGISTRY, exemption, joined, validate
from tools.ownership import Inventory, OwnershipError, git

PPC = ("core", "link", "sh", "link-sh", "powermac", "neg1")
DOC_SUFFIXES = (".md", ".png", ".jpg", ".jpeg", ".gif", ".webp", ".svg")
GATE_CHECKS = {"collection_contract", "landing_evidence", "registry_fields", "test_registration"}


def pc98_consumers(rows):
    return {(row["id"], config) for row in rows for config in row.get("pc98_distribution", ())}


def weekly_configurations(rows):
    return {(row["id"], config) for row in rows for config in row.get("weekly_only", ())}


def revision_media_inputs(root, revision, fd_inputs=None):
    from tools.deploy_manifests import CORE_MANIFEST_RELPATHS, machine_dirs, root_files

    inputs = ["docs/design/hwdev/hwdev_imports.md", "assets/ppc-fd-system.cfg",
              "assets/ipadic/*", "assets/mozc/*", "lib/mucom88/*", "LICENSES/mucom88/*"]
    def read(path):
        return git(root, "show", f"{revision}:{path}") if revision else (root / path).read_bytes()

    rows = []
    try:
        for path in CORE_MANIFEST_RELPATHS:
            entries = yaml.safe_load(read(path))["filesystem"]["files"]
            if not isinstance(entries, list):
                raise ValueError("invalid files")
            for entry in entries:
                if not isinstance(entry, dict) or type(entry.get("host_only", False)) is not bool:
                    raise ValueError("invalid files")
                host = entry["host"]
                hosts = host.values() if isinstance(host, dict) else [host]
                if not hosts or not all(isinstance(h, str) and h for h in hosts):
                    raise ValueError("invalid host")
                if not entry.get("host_only"):
                    inputs.extend(hosts)
                    rows.append(entry)
        legacy = "build/ppc-fd-root.json"
        if not (git(root, "ls-tree", revision, "--", legacy) if revision else (root / legacy).exists()):
            path = "build/packages.yaml"
            plan = yaml.safe_load(read(path))
            inputs.append(path)
            dirs = machine_dirs("powermac", {"user": "build/out/ppc-user/link-sh"}, plan)
            for name in plan["roots"]:
                entries = root_files(plan, name, rows, "powermac", dirs)
                inputs.extend(entries.values())
                if name == "fdroot" and fd_inputs is not None:
                    fd_inputs.update(entries.values())
            return inputs
        for path in ("build/ppc-fd-root.json", "build/ppc-ram-root.json"):
            entries = json.loads(read(path))
            if not isinstance(entries, dict) or not all(isinstance(v, str) and v for v in entries.values()):
                raise ValueError("invalid root entries")
            if path == "build/ppc-fd-root.json" and fd_inputs is not None:
                fd_inputs.update(entries.values())
            inputs.extend(entries.values())
            inputs.append(path)
    except (OSError, CalledProcessError, KeyError, TypeError, ValueError, yaml.YAMLError) as exc:
        raise ValueError(f"{path}: {exc}") from exc
    return inputs


def media_inputs(inventory):
    return revision_media_inputs(inventory.root, inventory.revision)


def scope(path, inventory, direct, product_inputs):
    if inventory is None:
        return "full"
    try:
        owner = inventory.lookup(path)
    except OwnershipError:
        return "full"
    name = Path(path).name
    if path.startswith(("tests/", "tools/ci/")):
        # A shared helper can have indirect consumers outside registry.sources.
        if path in (REGISTRY, GENERATED) or path.startswith("tests/support/"):
            return "full"
        return "checks" if direct or path == "tests/infra/ci.py" else "full"
    if (owner["public"] or owner["header_role"] == "fixed_contract" or path in inventory.tables["OWN_CONTRACT"]
            or name.endswith("_contract.h") or name.startswith("platform_") and name.endswith(".h")
            or path.startswith(("build/", ".github/", "sdk/"))
            or name in ("Makefile", "Cargo.toml", "Cargo.lock") or name.endswith(".mk")
            or path in ("tools/ownership.py", "sys/include/memmap.h",
                        "sys/kapi/kapi_generated.c", "sys/include/kapi_call_generated.h",
                        "sys/kern/exec/exec_kapi_init.inc")
            or name in ("callconv.h", "os32x_hdr.c", "os32x_hdr.h", "syscall_code.h")
            or "abi" in name or "generation" in name or owner["kind"] == "ビルドの定義"):
        return "full"
    claude_doc = path.startswith(".claude/") and Path(path).suffix.lower() in DOC_SUFFIXES
    if path.startswith(".claude/") and not claude_doc:
        return "full"
    if owner["kind"] == "文書" or claude_doc:
        if any(fnmatchcase(path, pattern) for pattern in product_inputs):
            return "full"
        return "docs"
    if path.startswith("userland/") and set(inventory.tables["OWN_COMPILE"].get(path, ())) & set(PPC):
        if "pc98" in inventory.tables["OWN_COMPILE"][path]:
            return "shared-userland"
        return "ppc-userland"
    if path.startswith("userland/ppc/"):
        return "ppc-userland"
    if path.startswith("userland/"):
        if path.startswith(("userland/shell/", "userland/lib/", "userland/gshell/", "userland/rust/")):
            if path not in inventory.tables["OWN_COMPILE"]:
                return "shared-userland"
        return "userland"
    if owner["target"] in ("x86", "pc98") or path.startswith(("sys/platform/pc98/", "sys/arch/x86/")):
        return "x86"
    if owner["target"] in ("ppc", "powermac") or path.startswith(("sys/platform/powermac/", "sys/arch/ppc/")):
        return "ppc"
    if path.startswith(("sys/", "lib/")) and owner["kind"] in ("共通実装", "デバイス固有実装"):
        return "kernel"
    return "full"


def impact(rows, paths, inventory, force=False, *, removed=None, media_paths=None):
    scopes = {}
    direct_pairs = set()
    path_inventories = {}
    media_changed = False
    for path in sorted(paths):
        owner_inventory = removed.get(path, inventory) if removed is not None else inventory
        path_inventories[path] = owner_inventory
        product_inputs = []
        if owner_inventory is not None:
            if not hasattr(owner_inventory, "media_inputs"):
                owner_inventory.media_inputs = media_inputs(owner_inventory)
            product_inputs = owner_inventory.media_inputs
        if media_paths is not None and path in media_paths:
            product_inputs = [*product_inputs, path]
        media_changed |= any(fnmatchcase(path, pattern) for pattern in product_inputs)
        direct = {r["id"] for r in rows if path == f'tests/{r["subsystem"]}/{r["id"]}.py'
                  or any(path == source or path.startswith(source + "/") for source in r["sources"])}
        if any(row["spec"]["path"] == path for row in rows):
            direct.add("test_registration")
        scopes[path] = scope(path, owner_inventory, direct, product_inputs)
        for name in direct:
            bundles = {"x86", "ppc", "host"}
            if scopes[path] in ("x86", "userland"):
                bundles.discard("ppc")
            if scopes[path] in ("ppc", "ppc-userland"):
                bundles.discard("x86")
            direct_pairs.update((name, bundle) for bundle in bundles)
    product_scopes = {"x86", "ppc", "kernel", "userland", "shared-userland", "ppc-userland"}
    declared_configs = set()
    shared_programs = set()
    if not force and "full" not in scopes.values() and product_scopes.intersection(scopes.values()):
        from tools.ownership_images import image_dependencies
        for path, kind in scopes.items():
            if kind not in product_scopes:
                continue
            owner_inventory = path_inventories[path]
            if not hasattr(owner_inventory, "declared_images"):
                try:
                    owner_inventory.declared_images = image_dependencies(owner_inventory, declared_only=True)
                except (OSError, CalledProcessError):
                    owner_inventory.declared_images = {}  # Unknown product inputs require the full plan.
            outputs = owner_inventory.declared_images.get(path, ())
            declared_configs.update(config for config, _ in outputs)
            if not outputs or Path(path).suffix not in (".c", ".asm", ".s", ".S"):
                scopes[path] = "full"
            elif any(config == "pc98" and output.startswith("userland/") and output.endswith((".elf", ".bin"))
                     for config, output in outputs):
                shared_programs.add(path)
    kinds = set(scopes.values())
    if shared_programs:
        kinds.add("userland")
    ppc_configs = declared_configs.intersection(PPC)
    for path, kind in scopes.items():
        if kind in ("ppc-userland", "shared-userland"):
            ppc_configs.update(set(path_inventories[path].tables["OWN_COMPILE"].get(path, PPC)).intersection(PPC))
    if "shared-userland" in kinds:
        kinds.add("userland")
    full = force or not paths or "full" in kinds
    docs_only = kinds == {"docs"} and not full
    cpu_bundles = kinds.intersection(("x86", "ppc"))
    if "kernel" in kinds:
        cpu_bundles.update(("x86", "ppc"))
    userland_checks = {"ring3_instructions", "c_dialect", "x86_media_build", "build_identity"}
    entries = []
    skipped = {}
    images = set(PPC) if full or "ppc" in cpu_bundles else set(ppc_configs)
    needs_distribution = full or "pc98" in declared_configs or "x86" in cpu_bundles or "userland" in kinds
    ppc_install = "powermac" in ppc_configs or "ppc" in cpu_bundles or media_changed
    pc98 = "distribution" if needs_distribution or ppc_install else "none"
    for row in rows:
        name = row["id"]
        for bundle, configs in row["arch"].items():
            selected = full or (name, bundle) in direct_pairs and (bundle == "host" or not docs_only)
            if ppc_install and (name == "ppc_install_media" or bundle == "x86" and name == "x86_media_build"):
                selected = True
            if bundle in cpu_bundles and name != "ring3_instructions":
                selected = True
            if "userland" in kinds and bundle == "x86" and name in userland_checks:
                selected = True
            if bundle == "host":
                selected |= bool(cpu_bundles) and name == "src_owner"
                selected |= "checks" in kinds and name in GATE_CHECKS
                selected |= "docs" in kinds and name.startswith("docs_")
            qemu = row["environment"].startswith("qemu-ppc")
            for config in configs:
                matches_config = bundle == "ppc" and config in ppc_configs and (qemu or name in (
                    "c_dialect", "ppc_media_build", "build_identity"))
                if selected or matches_config:
                    entries.append([name, config])
                    if qemu or name == "ppc_media_build":
                        images.add(config)
                    elif name == "x86_media_build":
                        pc98 = "distribution"
                else:
                    skipped[f"{name}/{config}"] = "outside changed ownership and registered inputs"
    if "docs" in kinds and not docs_only:
        images.add("core")
        if pc98 == "none":
            pc98 = "fd"
    products = {"pc98": pc98 != "none", "pc98-distribution": pc98 == "distribution",
                "sdk": full, "userland": full or "userland" in kinds}
    products.update({f"ppc-{image}": image in images for image in PPC})
    omitted = {product: "not required by " + ", ".join(sorted(kinds)) for product, active in
               products.items() if not active}
    return dict(omitted_products=omitted, paths=scopes, full=full, entries=entries, skipped=skipped, pc98=pc98,
                powerpc=[image for image in PPC if image in images], sdk=full,
                userland=full or "userland" in kinds)


def read_inventory(root, revision):
    try:
        return Inventory(root, revision)
    except (ValueError, OSError, CalledProcessError):
        return None  # The full run includes the ownership diagnostic.


def comparison_inputs(root, base, sha, changes=None):
    # Callers supply the comparison base. With rename detection off, the old
    # name is a deletion and the new name is an addition.
    if changes is None:
        diff = git(root, "diff", "--no-renames", "--name-status", "-z", base, sha, "--")
        fields = diff.decode().split("\0")[:-1]
        changes = dict(zip(fields[1::2], fields[::2]))
    inventory = read_inventory(root, sha)
    deleted = {path for path, status in changes.items() if status == "D"}
    removed = {}
    if deleted:
        baseline = read_inventory(root, base)
        removed = dict.fromkeys(deleted, baseline)
    return changes, inventory, removed


REGISTRY_CHECKS = {("registry_fields", "local"), ("test_registration", "local")}
SOURCE_CHECKS = {("src_owner", "local"), ("build_sources", "pc98"),
                 ("include_layers", "pc98"), ("link_layers", "pc98")}
DOC_CHECKS = {(name, "local") for name in ("docs_links", "docs_navigation", "docs_source_refs", "docs_status")}
STRUCTURAL_CHECKS = {name for name, _ in SOURCE_CHECKS | REGISTRY_CHECKS | DOC_CHECKS} | {
    "c_dialect", "build_identity", "x86_media_build", "ppc_media_build", "ppc_install_media"}
IMAGE_RECIPES = {"tools/ci/image/" + name for name in (
    "Dockerfile", "allow.txt", "apt.txt", "audit.py", "build-audit.sh", "build.sh", "builder.txt",
    "install-packages.sh", "notice.py", "smoke.sh")}
KAPI_FILES = set("""sdk/kapi.json sdk/gen_kapi.py sdk/kapi_rust_gen.py sdk/rust/os32api/src/kapi_generated.rs
sys/include/kapi_call_generated.h
sys/include/ppc_kapi_adapter_generated.h sdk/include/os32/os32_kapi_generated.h
sdk/include/os32/os32_kapi_slots.h sys/kapi/kapi_generated.c sys/kern/exec/exec_kapi_init.inc
sdk/include/os32/os32_generations.h sdk/os32_generations.py sdk/rust/os32api/src/generations.rs
sdk/include/os32/os32_unit_stamp.h sdk/crt/generations.inc sdk/link/generations.ld sdk/link/app.ld sdk/link/ppc/app.ld sdk/link/app_sys.ld
sdk/link/ppc/app_sys.ld sdk/link/shlib.ld build/os32.ld""".split())


def registered_keys(rows):
    return [(row["id"], cfg) for row in rows for configs in row["arch"].values() for cfg in configs]


def direct_checks(rows, path, target=None, *, deleted=False):
    keys, excluded = set(), set()
    covered = False
    test = path.startswith("tests/") and path != "tests/support/media.py"
    for row in rows:
        body = path == f'tests/{row["subsystem"]}/{row["id"]}.py'
        legacy = any(path == s or path.startswith(s + "/") for s in row["sources"])
        for cpu, configs in row["arch"].items():
            target_matches = not (cpu == "ppc" and target in ("x86", "pc98")
                                  or cpu == "x86" and target in ("ppc", "powermac"))
            for cfg in configs:
                match = (path in row["config_sources"][cfg] if "config_sources" in row
                         else legacy and target_matches)
                replaced = any(m.get("replace") == path and m["config"] == cfg for m in row["mutations"])
                if not (body or match or replaced):
                    continue
                group = row["class"]
                if deleted or group in ALWAYS or test or replaced or class_owns(group, path):
                    keys.add((row["id"], cfg))
                    covered |= group not in ("boot", "devtool") and cfg not in row.get("weekly_only", ())
                else:
                    excluded.add((row["id"], cfg))
    # Boot, tooling and weekly-only configurations leave regular runs without behaviour checks.
    return keys if covered else keys | excluded


KAPI_JSON = "sdk/kapi.json"
KAPI_SHARED = "sdk/include/os32/os32_kapi_shared.h"
KAPI_SDK = {KAPI_JSON, KAPI_SHARED, "sdk/os32_generations.py",
            "sdk/include/os32/os32_kapi_generated.h", "sdk/include/os32/os32_kapi_slots.h",
            "sdk/include/os32/os32_generations.h", "sdk/rust/os32api/src/generations.rs",
            "sdk/rust/os32api/src/kapi_generated.rs"}
KAPI_GENERATORS = {"sdk/gen_kapi.py", "sdk/kapi_rust_gen.py", "sdk/kapi_abi_x86.py",
                   "sdk/target_profile.py", "sdk/kapi_target_ppc.py"}
KAPI_VERIFY = {("kapi_abi", "pc98"), ("kapi_abi", "core"), ("kapi_sync", "pc98"), ("kapi_sync", "link-sh")}


def kapi_snapshot(root, revision):
    def read(path):
        return git(root, "show", f"{revision}:{path}") if revision else (root / path).read_bytes()

    spec = json.loads(read(KAPI_JSON))
    version = spec.pop("version")
    api = spec.pop("api")
    spec.pop("includes", None)
    spec.pop("externs", None)
    header = read(KAPI_SHARED)
    definition = rb"(?m)^[ \t]*#[ \t]*define[ \t]+KAPI_VERSION\b(.*)$"
    value, = re.findall(definition, header)
    number = re.fullmatch(rb"\s*([0-9]+)\s*(?:/\*.*\*/|//.*)?", value)
    if not number or type(version) is not int or int(number[1]) != version or not isinstance(api, list):
        raise ValueError("invalid KAPI version or API array")
    return spec, version, api, re.sub(definition, b"KAPI_VERSION", header)


def kapi_append(root, base, sha, changes):
    if not base or changes.get(KAPI_JSON) != "M" or changes.get(KAPI_SHARED) != "M":
        return False
    if KAPI_GENERATORS.intersection(changes) or any(changes[p] != "M" for p in KAPI_SDK.intersection(changes)):
        return False
    try:
        old, version, before, header = kapi_snapshot(root, base)
        new, current, after, shared = kapi_snapshot(root, sha)
        names = {entry["name"] for entry in after}
        return (old == new and version + 1 == current and header == shared
                and len(before) < len(after) <= new["func_capacity"]
                and before == after[:len(before)] and len(names) == len(after))
    except (CalledProcessError, OSError, ValueError, TypeError, KeyError, AttributeError):
        return False


def candidate_direct(rows, root, base, changes, sha=None):
    """Direct acceptance rows only. Candidate CI uses the regular KAPI inputs."""
    paths = set(changes)
    keys = set()
    if kapi_append(root, base, sha, changes):
        paths -= KAPI_SDK
        keys.update(KAPI_VERIFY)
    for path in paths:
        keys.update(direct_checks(rows, path, deleted=changes[path] == "D"))
    return keys


def check_scope(path, owner, direct, deployed):
    if owner is None:
        return "full"
    name = Path(path).name
    if path in (REGISTRY, GENERATED):
        return "registry"
    if Path(path).parent == Path("build/sources") and name.endswith(".mk"):
        return "sources"
    if path in IMAGE_RECIPES or path in (".github/workflows/ci-image.yml", "tools/ci/land_gate.py",
                                         "tools/ci_fetch.sh", "tools/ci/media_ancestor.py"):
        return "gate"
    if path.startswith("tests/support/fixtures/"):
        return "checks" if direct else "gate"
    if (path.startswith(("tests/support/", "build/", ".github/")) or path in KAPI_FILES
            or path in ("tests/infra/ci.py", "sys/include/memmap.h", "tools/ci/image/key.sh",
                        "tools/ci/image/registry.py", "tools/ci/image/inputs.txt",
                        "tools/gen_memmap.py", "sdk/os32x_hdr.py")
            or path.startswith("tools/ownership") or name in ("Makefile", "Cargo.toml", "Cargo.lock",
            "callconv.h", "os32x_hdr.c", "os32x_hdr.h", "syscall_code.h") or name.endswith(".mk")
            or (owner["kind"] != "文書" and not path.startswith("tests/")
                and ("generation" in name or "abi" in name))):
        return "full"
    if path.startswith(("tests/", "tools/")) and direct:
        return "checks"
    if deployed:
        return "product"
    if owner["kind"] == "文書":
        if Path(path).suffix.lower() in (".py", ".sh", ".bash", ".ps1"):
            return "checks" if direct else "full"
        if path.startswith(".claude/") and Path(path).suffix.lower() not in DOC_SUFFIXES:
            return "full"
        return "docs"
    if owner["kind"] == "ビルドの定義":
        return "full"
    if path.startswith(("sys/", "userland/", "lib/", "sdk/", "boot/")) and Path(path).suffix in (
            ".S", ".s", ".asm", ".c", ".h", ".inc", ".rs"):
        return "product"
    return "checks" if direct else "full"


def select_checks(rows, old_rows, changes, inventory, removed, products, gate, force=False, media_paths=None, fd_inputs=()):
    ordered = registered_keys(rows)
    available = set(ordered)
    old = {r["id"]: r for r in old_rows}
    registry = {r["id"]: r for r in rows}
    keys, scopes, related = set(), {}, {}
    full = force or gate == "weekly" or not changes
    for path, status in changes.items():
        source_inventory = removed.get(path, inventory)
        try:
            owner = source_inventory.lookup(path) if source_inventory else None
        except OwnershipError:
            owner = None
        inputs = old_rows if status == "D" else rows
        matches = direct_checks(inputs, path, owner["target"] if owner else None, deleted=status == "D")
        direct = matches & available
        deployed = (path in media_paths if media_paths is not None else
                    source_inventory and any(fnmatchcase(path, p) for p in source_inventory.media_inputs))
        kind = check_scope(path, owner, matches, deployed)
        scopes[path] = kind
        if kind == "registry":
            changed = [r for r in rows if r != old.get(r["id"])]
            selected = set(registered_keys(changed)) | REGISTRY_CHECKS
        elif kind == "sources":
            selected = SOURCE_CHECKS | direct
        elif kind == "docs":
            selected = DOC_CHECKS | direct
            if any(r["spec"]["path"] == path for r in inputs):
                selected.add(("test_registration", "local"))
        else:
            selected = direct.copy()
            if kind == "gate":
                selected.update((n, "local") for n in GATE_CHECKS)
        if kind in ("sources", "product") and products["pc98"] == "distribution":
            selected.add(("x86_media_build", "pc98"))
            if gate == "main":
                selected.add(("build_identity", "pc98"))
        if (status in ("A", "D") and owner and Path(path).parts[0] in source_inventory.tables["OWN_SOURCE_ROOT"]
                and Path(path).suffix in (".S", ".s", ".asm", ".c")):
            selected.add(("build_sources", "pc98"))
        if kind == "full":
            selected.update(k for k in ordered if k[0] in STRUCTURAL_CHECKS or k[0] in GATE_CHECKS)
        keys.update(selected)
        related[path] = {(n, c) for n, c in direct if n not in STRUCTURAL_CHECKS
                         and kind != "registry" and not exemption(registry[n], c, gate)}
    # An unrelated broad scope alone does not require a 7450 installation.
    install = ("ppc_hdd_install_7450", "powermac")
    if changes.keys() & fd_inputs:
        keys.add(install)
    if full:
        keys = available
    # Check scope can expand beyond product scope, including to all checks.
    if keys & pc98_consumers(rows) and products["pc98"] != "distribution":
        omitted = products.get("omitted_products", {}).copy()
        omitted.pop("pc98", None)
        omitted.pop("pc98-distribution", None)
        products = dict(products, pc98="distribution", omitted_products=omitted)
    return dict(products, full=full, paths=scopes, entries=[list(k) for k in ordered if k in keys],
                skipped={f"{n}/{c}": "outside changed ownership and registered inputs"
                         for n, c in ordered if (n, c) not in keys}), related


def comparison(root, rows, base, sha, force, gate="main", *, changes=None):
    changes, inventory, removed = comparison_inputs(root, base, sha, changes)
    fd_inputs = set()
    current = revision_media_inputs(root, sha, fd_inputs)
    if inventory is not None:
        inventory.media_inputs = current
    old_patterns = []
    unknown_media = False
    if any(s != "A" for s in changes.values()):
        try:
            old_patterns = revision_media_inputs(root, base, fd_inputs)
        except ValueError:
            unknown_media = True
        for owner in removed.values():
            if owner is not None:
                owner.media_inputs = old_patterns
    media_paths = {p for p, s in changes.items() if any(fnmatchcase(p, pattern)
                  for pattern in ((current if s != "D" else []) + (old_patterns if s != "A" else [])))}
    unknown_registry = False
    try:
        text = git(root, "show", f"{base}:{REGISTRY}").decode()
        generated = git(root, "show", f"{base}:{GENERATED}").decode()
        old_rows = validate(joined(text, generated))
    except (CalledProcessError, ValueError, TypeError, KeyError, AttributeError):
        old_rows = []
        unknown_registry = True
    force |= gate == "weekly" or unknown_media
    products = impact(rows, {} if unknown_media else changes, inventory, force, removed=removed, media_paths=media_paths)
    return select_checks(rows, old_rows, changes, inventory, removed, products, gate, force or unknown_registry,
                         media_paths, fd_inputs)[0]
