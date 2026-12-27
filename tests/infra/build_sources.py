# 期待の出所: docs/design/build/ownership.md「製品のコンパイル集合」。
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.media import Failure, main
from tests.support.product import product_recipes, recipe_lines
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
    missing = tests - other_tests
    if missing:
        raise Failure(f"PowerMac missing diagnostics {sorted(missing)}")


def verify(config):
    check_user_outputs()
    inventory = Inventory(Path.cwd())
    built = set()
    for image in ("pc98", "powermac", "core", "link"):
        objects, _ = product_recipes(image)
        built.update(source for source, _ in objects.values())
    errors = []
    roles = inventory.tables["OWN_BUILD_ROLE"]
    roots = inventory.tables["OWN_SOURCE_ROOT"]
    for name in sorted(inventory.paths):
        path = Path(name)
        if (path.parts[0] in roots and path.suffix in (".S", ".s", ".asm", ".c")
                and name not in built and name not in roles):
            errors.append(f"{name} source has no compilation or declared purpose")
    if errors:
        raise Failure("\n".join(sorted(errors)))


if __name__ == "__main__":
    main(lambda config: None, verify)
