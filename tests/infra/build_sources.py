# 期待の出所: docs/decisions/ppc/PPC_SHELL_ALIGN_X86_DESIGN.md「製品のコンパイル集合」。
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tests.support.product import product_target, PPC, declared_sources, recipe_lines, recipes
from tools.ownership import Inventory


# docs/08_build.md「USER の静的ライブラリと診断」。配布表とは独立に、
# make が実際にアーカイブと OS32X を作る命令を両機種で照合する。
def user_outputs(config):
    archives = {Path(m[1]).name for line in recipe_lines(config, ("libs",))
                if (m := re.search(r"-ar rcsD (\S+\.a) ", line))}
    tests = {m[1] for line in recipe_lines(config, ("programs",))
             if (m := re.search(r"mkos32x\.py \S+ \S+/diag/(\w+)\.bin ", line))}
    if not archives or not tests:
        raise Failure(f"{config} missing USER build recipes")
    return archives, tests


def check_user_outputs():
    libs, tests = user_outputs("pc98")
    other_libs, other_tests = user_outputs("powermac")
    if libs != other_libs:
        raise Failure(f"USER archives differ {sorted(libs ^ other_libs)}")
    if "mpegcs" in tests:
        tests.remove("mpegcs")
        tests.add("mpegc")
    missing = tests - other_tests
    if missing:
        raise Failure(f"PowerMac missing diagnostics {sorted(missing)}")


def verify(config):
    if config == "pc98":
        check_user_outputs()
    inventory = Inventory(Path.cwd())
    expected = declared_sources(inventory, config)
    absent = {name for name in expected if not name.startswith("build/out/") and (name not in inventory.paths or not Path(name).is_file())}
    if absent:
        raise Failure("\n".join(f"{config} {name} missing input" for name in sorted(absent)))
    media = {"pc98": "pc98-dev-iso", "powermac": "private-iso"}[product_target(config)[1]]
    objects, _ = recipes(config, ("all", media))
    actual = {source for source, _ in objects.values()}
    errors = [f"{config} {name} missing from compilation" for name in expected - actual]
    errors.extend(f"{config} {name} unexpected compilation" for name in actual - expected)
    roles = inventory.tables["OWN_BUILD_ROLE"]
    roots = inventory.tables["OWN_SOURCE_ROOT"]
    registered = set(expected)
    for other in ("pc98", *PPC):
        if other != config:
            registered.update(declared_sources(inventory, other))
    for name in sorted(inventory.paths):
        path = Path(name)
        if (path.parts[0] in roots and path.suffix in (".S", ".s", ".asm", ".c")
                and name not in registered and name not in roles):
            errors.append(f"{name} source has no compilation or declared purpose")
    if errors:
        raise Failure("\n".join(sorted(errors)))


if __name__ == "__main__":
    main(lambda config: None, verify)
