"""Check weekly exemptions, local CPU selection and path classification."""
from contextlib import redirect_stdout
import io
from pathlib import Path
import subprocess
import sys
from types import SimpleNamespace
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.infra import ci
from tests.infra.collection_contract import check
from tests.support.impact import check_scope, scope, select_checks, registered_keys
from tests.support.media import main
from tools.ownership import Inventory


def verify_exemptions():
    row = dict(gates=["push", "main"], weekly_only=["local"])
    for gate in ("push", "main"):
        check(ci.exemption(row, "local", gate) == ("NOT_APPLICABLE", f"gate {gate}: weekly only"),
              "weekly-only ran on a candidate")
    check(ci.exemption(row, "local", "weekly") is None,
          "weekly gate skipped a weekly-only configuration")


def verify_local_plan():
    args = SimpleNamespace(command="run", check="link_layers", config=None, all_configs=False,
                           full=False, gate="main", base=None, plan_file=None, bundle=None)
    rows = ci.load(ci.ROOT)
    plan = list(ci.selection(rows, args))

    with patch.object(ci, "worktree_changes", return_value=["userland/cmds/pc98/v86.c"]):
        output = io.StringIO()
        with redirect_stdout(output):
            selected = ci.local_plan(rows, plan, args)
        check([config for _, _, config in selected] == ["pc98"] and "NOT_SELECTED (userland)" in output.getvalue(),
              "local CPU from another check")
    with patch.object(ci, "worktree_changes", return_value=["unknown/path"]):
        check(ci.local_plan(rows, plan, args) == plan, "local unknown path")
    with patch.object(ci, "git", side_effect=subprocess.CalledProcessError(
            128, ["git", "merge-base", "origin/main", "HEAD"])):
        output = io.StringIO()
        with redirect_stdout(output):
            selected = ci.local_plan(rows, plan, args)
        check(selected == plan and "merge-base" in output.getvalue(), "local missing comparison base")


def verify(config):
    verify_exemptions()
    inventory = Inventory(ci.ROOT)
    inventory.paths.update((".claude/skills/tool.py", ".claude/skills/diagram.png", "unknown/file"))
    for path, expected in ((".claude/skills/tool.py", "full"),
                           (".claude/skills/diagram.png", "docs"),
                           ("unknown/file", "full")):
        check(scope(path, inventory, False, ()) == expected, f"path scope: {path} must be {expected}")
    rows = ci.load(ci.ROOT)
    for gate, force in (("weekly", False), ("main", True)):
        result, _ = select_checks(rows, rows, {"docs/INDEX.md": "M"}, inventory, {},
                                  dict(pc98="none"), gate, force, media_paths=set())
        check([tuple(k) for k in result["entries"]] == registered_keys(rows), "explicit full selection")
    for path in ("tests/registry.toml", "tests/registry.config_sources.toml"):
        check(scope(path, inventory, True, ()) == "full", path)
        check(check_scope(path, inventory.lookup(path), True, False) == "registry", path)
    verify_local_plan()


if __name__ == "__main__":
    main(lambda config: None, verify)
