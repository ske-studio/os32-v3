"""Find the first parent when the requested revision changes only documentation."""
from pathlib import Path
import re
from subprocess import CalledProcessError
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
from tests.support.impact import media_inputs, scope
from tools.ownership import Inventory, git


def docs_parent(root, head):
    if not re.fullmatch(r"[0-9a-f]{40}", head):
        raise ValueError("完全な SHA を指定してください")
    parent = git(root, "rev-parse", "--verify", "--end-of-options", f"{head}^1").decode().strip()
    inventory = Inventory(root, head)
    inputs = media_inputs(inventory)
    paths = git(root, "diff", "--no-renames", "--name-only", "-z", parent, head, "--")
    if any(scope(path, inventory, (), inputs) != "docs" for path in paths.decode().split("\0")[:-1]):
        raise ValueError(f"{head} に文書以外の差分があります")
    return parent


if __name__ == "__main__":
    try:
        print(docs_parent(Path.cwd(), sys.argv[1]))
    except (ValueError, OSError, CalledProcessError, ImportError) as exc:
        sys.exit(f"ci_fetch.sh: 媒体を探すための親の確認に失敗しました: {exc}")
