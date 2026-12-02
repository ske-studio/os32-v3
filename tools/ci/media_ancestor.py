"""Find the first parent when the requested revision changes only documentation."""
from pathlib import Path
import re
from subprocess import CalledProcessError
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.impact import comparison_inputs, media_inputs, scope
from tools.ownership import git


def docs_parent(root, head):
    if not re.fullmatch(r"[0-9a-f]{40}", head):
        raise ValueError("完全な SHA を指定してください")
    parent = git(root, "rev-parse", "--verify", "--end-of-options", f"{head}^1").decode().strip()
    paths, inventory, removed = comparison_inputs(root, parent, head)
    inputs = {owner: media_inputs(owner) for owner in {inventory, *removed.values()} if owner is not None}
    for path in paths:
        owner = removed.get(path, inventory)
        if scope(path, owner, (), inputs.get(owner, ())) != "docs":
            raise ValueError(f"{head} に文書以外の差分があります")
    return parent


if __name__ == "__main__":
    try:
        print(docs_parent(Path.cwd(), sys.argv[1]))
    except (ValueError, OSError, CalledProcessError, ImportError) as exc:
        sys.exit(f"ci_fetch.sh: 媒体を探すための親の確認に失敗しました: {exc}")
