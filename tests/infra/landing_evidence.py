"""Exercise the integration verdict with synthetic API replies."""
import hashlib
import io
import json
from pathlib import Path
import os
import subprocess
import sys
import tempfile
import zipfile
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from tests.support.impact import impact
from tests.support.media import Failure, main
from tools.ownership import Inventory
from tools.ci import land_gate as gate


def selection_artifact(run, docs_verdict=None):
    previous = "b" * 40
    rows = '[[check]]\nid = "example"\ngates = ["main"]\nweekly_only = ["weekly"]\nmutations = []'
    expected = dict(pc98="none", powerpc=["core"], entries=[["example", "core"], ["example", "weekly"]],
                    skipped={"other/local": "outside changed ownership and registered inputs"})
    plan = dict(base=previous, selection=expected.copy(), entries=[dict(id="example", config="core")],
                identity=dict(sha=run["head_sha"], kapi_base=previous, run="19", attempt="2",
                              gate="main", mutate=True))

    summary = dict(rc=0, errors=[], selection=expected, identity=plan["identity"],
                   rows=[dict(id="example", config="core", status="PASS", reason="", mutations={})])

    def compare(root, registry, base, sha, force):
        if docs_verdict is not None:
            return impact(registry, ["docs/INDEX.md"], Inventory(root), force)
        return expected

    if docs_verdict is not None:
        rows = """[[check]]
id = "docs_fixture"
subsystem = "tools"
gates = ["main"]
mutations = []
arch = {host = ["local"]}
environment = "python-yaml"
sources = []
spec = {path = "docs/INDEX.md"}
"""
        expected = compare(ROOT, gate.tomllib.loads(rows)["check"], previous, run["head_sha"], False)
        plan.update(selection=expected, entries=[dict(id="docs_fixture", config="local")])
        summary.update(selection=expected,
                       rows=[dict(id="docs_fixture", config="local", status="PASS", reason="", mutations={})])

    def read_plan():
        base = f"repos/{run['head_repository']['full_name']}/actions" if docs_verdict is not None else ""
        commands = {("git", "rev-parse", "origin/main"): previous.encode(),
                    ("git", "merge-base", "--is-ancestor", previous, run["head_sha"]): b"",
                    ("git", "show", run["head_sha"] + ":tests/registry.toml"): rows.encode()}
        artifacts = []
        for ident, name, filename, payload in (
                (42, "plan-2", "plan.json", plan),
                (43, f"verified-{run['head_sha']}-a2", "summary.json", summary)):
            contents = io.BytesIO()
            with zipfile.ZipFile(contents, "w") as archive:
                archive.writestr(filename, json.dumps(payload))
            data = contents.getvalue()
            artifacts.append(dict(name=name, expired=False, id=ident,
                                  digest="sha256:" + hashlib.sha256(data).hexdigest()))
            commands["gh", "api", f"{base}/artifacts/{ident}/zip"] = data
        with patch.object(gate, "command", side_effect=lambda *args: commands[args]), \
             patch.object(gate, "comparison", side_effect=compare):
            if docs_verdict is not None:
                return docs_verdict(artifacts)
            return gate.planned_boots(base, run, artifacts)

    if docs_verdict is not None:
        if read_plan():
            raise Failure("empty docs boot evidence rejected")
        return

    if read_plan() != ({"powermac"}, "none"):
        raise Failure("wrong boot evidence for a PowerMac-only plan")
    plan["entries"][0]["bundle"] = "ppc-guest-1"
    expected["entries"].append(["example", "link"])
    plan["entries"].append(dict(id="example", config="link", bundle="ppc-net-1"))
    summary["rows"].append(dict(summary["rows"][0], config="link"))
    if read_plan() != ({"powermac"}, "none"):
        raise Failure("split PowerPC plan rejected")
    with patch.dict(summary, rows=summary["rows"][:1]):
        try:
            read_plan()
        except ValueError:
            pass
        else:
            raise Failure("missing second PPC bundle accepted")
    with patch.dict(plan["entries"][0], bundle="x86-checks-1"), \
         patch.dict(plan["entries"][1], bundle="x86-checks-2"):
        if read_plan() != ({"powermac"}, "none"):
            raise Failure("split x86 plan rejected")
    for field, changed in (("base", run["head_sha"]), ("entries", []),
                           ("selection", dict(expected, skipped={})),
                           ("identity", dict(plan["identity"], attempt="1"))):
        with patch.dict(plan, {field: changed}):
            try:
                read_plan()
            except ValueError:
                continue
            raise Failure(f"invalid selection {field} accepted")
    for field, changed in (("rc", 1), ("rows", []), ("selection", {}),
                           ("rows", [dict(summary["rows"][0], status="FAIL"), summary["rows"][1]]),
                           ("rows", [dict(summary["rows"][0], mutations={"extra": {"result": "RED"}}), summary["rows"][1]]),
                           ("identity", dict(summary["identity"], run="18")),
                           ("identity", dict(summary["identity"], attempt="1"))):
        with patch.dict(summary, {field: changed}):
            try:
                read_plan()
            except ValueError:
                continue
            raise Failure(f"invalid summary {field} accepted")


def verify_media_ancestor():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)

        def git(*args):
            return subprocess.check_output(["git", *args], cwd=root, text=True).strip()

        def write(path, text):
            target = root / path
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text)

        def commit(message):
            git("add", ".")
            git("-c", "user.name=Media Test", "-c", "user.email=media@example.invalid",
                "-c", "commit.gpgsign=false", "commit", "-qm", message)
            return git("rev-parse", "HEAD")

        git("init", "-q")
        write("build/sources/ownership.mk",
              "OWN_DIRECTORY += docs|文書|-\nOWN_PLACEMENT += docs|文書\n"
              "OWN_DIRECTORY += .claude/skills|文書|-\nOWN_PLACEMENT += .claude/skills|文書\n")
        write("build/sdk.mk", "")
        for path in ("build/core.yaml", "userland/deploy.yaml"):
            write(path, "filesystem: {files: [{host: docs/product.md}]}\n")
        for path in ("build/ppc-fd-root.json", "build/ppc-ram-root.json"):
            write(path, "{}")
        write("docs/readme.md", "initial")
        write("docs/product.md", "initial")
        media = commit("media")
        write("docs/readme.md", "first docs change")
        docs = commit("docs with a VERIFIED marker")
        write("docs/readme.md", "second docs change")
        tip = commit("docs without a run")
        (root / "docs/readme.md").rename(root / "docs/renamed.md")
        renamed = commit("renames a document")
        (root / "docs/renamed.md").unlink()
        deleted = commit("deletes a document")
        git("checkout", "-q", "--detach", tip)
        (root / "docs/product.md").unlink()
        product_deleted = commit("deletes a media input")
        git("checkout", "-q", "--detach", tip)
        write("docs/product.md", "changed product input")
        mixed = commit("changes a media input despite the path being under docs")
        git("checkout", "-q", "--detach", tip)
        write(".claude/skills/tool.py", "print(1)")
        script = commit("adds a script inside a documentation directory")

        fake = root / "bin/gh"
        write("bin/gh", """#!/bin/bash
case "$1 $2" in
    'auth status') exit 0 ;;
    'run list')
        while [[ "$1" != --commit && $# -gt 1 ]]; do shift; done
        case "$2" in
            "$MEDIA")
                printf '[{"databaseId":21,"headSha":"%s","headBranch":"main","createdAt":"now"},' "$2"
                printf '{"databaseId":19,"headSha":"%s","headBranch":"wt/int-media","createdAt":"earlier"}]\n' "$2"
                exit 0
                ;;
            "$DOCS") id=20 ;;
            *) echo '[]'; exit 0 ;;
        esac
        printf '[{"databaseId":%s,"headSha":"%s","headBranch":"main","createdAt":"now"}]\n' "$id" "$2"
        ;;
    'api --paginate')
        case "$3" in
            */19/artifacts*) printf 'os32-wt-int-media-%.7s-a2\nverified-%s-a2\n' "$MEDIA" "$MEDIA" ;;
            */21/artifacts*) printf 'verified-%s-a2\n' "$MEDIA" ;;
            */20/artifacts*) printf 'verified-%s-a2\n' "$DOCS" ;;
            *) exit 2 ;;
        esac
        ;;
    'api repos/'*) echo '{"run_attempt":2,"status":"completed"}' ;;
    *) exit 2 ;;
esac
""")
        fake.chmod(0o755)
        env = dict(os.environ, PATH=str(fake.parent) + os.pathsep + os.environ["PATH"],
                   MEDIA=media, DOCS=docs)
        command = ["bash", ROOT / "tools/ci_fetch.sh", "--dry-run", "--media-ancestor", "--sha"]
        for candidate in (tip[:12], renamed, deleted):
            result = subprocess.run([*command, candidate], cwd=root, env=env, capture_output=True, text=True)
            if result.returncode != 0 or f"media:     {media}" not in result.stdout \
                    or f"artifact: os32-wt-int-media-{media[:7]}-a2" not in result.stdout:
                raise Failure(f"docs ancestry did not select media: {candidate}: {result.stdout}{result.stderr}")

        for candidate in (mixed, script, product_deleted):
            result = subprocess.run([*command, candidate], cwd=root, env=env, capture_output=True, text=True)
            if result.returncode != 1 or "文書以外の差分" not in result.stderr or "artifact:" in result.stdout:
                raise Failure(f"non-doc ancestry was not refused: {result.stdout}{result.stderr}")


def verify(config):
    sha = "a" * 40
    repo = "owner/project"
    run = dict(id=19, run_attempt=2, head_sha=sha, event="push", workflow_id=3,
               head_branch="wt/int-example", head_repository={"full_name": repo},
               status="completed", conclusion="success")

    selection_artifact(run)
    verify_media_ancestor()
    evidence = dict(sha=sha, run_id=19, attempt=2,
                    boots=[dict(machine=m, sha=sha) for m in ("pc98", "powermac")])

    boot = dict(machine="pc98", sha=sha, run_id=19, attempt=2, artifact_id=1,
                sha256="digest", result="success", reached="shell", log=__file__, media=__file__)
    with patch.object(gate, "medium_digest", return_value="digest"), patch.object(gate, "digest", return_value="digest"):
        gate.verify_boot("", run, [], "distribution", dict(boot, selftest_fail=0))
        gate.verify_boot("", run, [], "distribution", dict(boot, machine="powermac"))
        fd = dict(boot, boot_kind="fd", filename="os32_boot.d88", ver_commit=sha[:7],
                  ver_image_crc="12ab3456", ver_loader="FD")
        gate.verify_boot("", run, [], "fd", fd)
        for plan, record, message in (
                ("distribution", dict(fd, selftest_fail=0), "FD accepted for distribution"),
                ("fd", dict(boot, selftest_fail=0), "HDD accepted for FD plan"),
                ("fd", dict(fd, ver_commit="b" * 7), "wrong FD Commit accepted"),
                ("fd", dict(fd, ver_commit=""), "missing FD Commit accepted"),
                ("fd", dict(fd, ver_image_crc=""), "missing FD Image CRC accepted"),
                ("fd", dict(fd, ver_loader="HDD"), "wrong FD loader accepted")):
            try:
                gate.verify_boot("", run, [], plan, record)
            except ValueError:
                continue
            raise Failure(message)
        for extra in ({}, {"selftest_fail": 1}, {"selftest_fail": False}, {"selftest_fail": "0"}):
            try:
                gate.verify_boot("", run, [], "distribution", dict(boot, **extra))
            except ValueError as exc:
                if "selftest_fail" in str(exc):
                    continue
                raise
            raise Failure("invalid PC-98 selftest count accepted")

    with tempfile.TemporaryDirectory() as tmp:
        fake = Path(tmp) / "gh"
        fake.write_text("""#!/bin/bash
case "$1 $2" in
    'auth status') exit 0 ;;
    'run list') echo '[{"databaseId":19,"headSha":"%s","headBranch":"wt/int-example","createdAt":"now"}]' ;;
    'api --paginate') echo "$NAMES" ;;
    'api repos/'*) echo '{"run_attempt":2,"status":"completed"}' ;;
    *) exit 2 ;;
esac
""" % sha)
        fake.chmod(0o755)
        product = f"os32-wt-int-example-{sha[:7]}-a2"
        for names, options, rc, state in (
            ([product], [], 1, "BUILT"),
            ([product], ["--allow-built"], 0, "BUILT"),
            ([product, f"verified-{sha}-a1"], [], 1, "BUILT"),
            ([product, f"verified-{sha}-a2"], [], 0, "VERIFIED"),
        ):
            result = subprocess.run(["bash", ROOT / "tools/ci_fetch.sh", "--dry-run", *options],
                env=dict(os.environ, PATH=tmp + os.pathsep + os.environ["PATH"], NAMES="\n".join(names)),
                capture_output=True, text=True)
            if result.returncode != rc or state not in result.stdout + result.stderr:
                raise Failure(f"incorrect fetch policy for {state}: {result.stdout}{result.stderr}")

    def api(url):
        return {f"repos/{repo}/actions/workflows/restructure-build.yml": {"id": 3},
                f"repos/{repo}/actions/runs/19": run}[url]

    artifacts = [dict(name=f"verified-{sha}-a2", expired=False)]

    def pages(url, field, query):
        if (url, field, query) != (f"repos/{repo}/actions/runs/19/artifacts", "artifacts", {}):
            raise Failure("unexpected evidence query")
        return artifacts

    with patch.object(gate, "api", side_effect=api), patch.object(gate, "pages", side_effect=pages), \
         patch.object(gate, "verify_boot") as verify_boot:
        try:
            gate.verify(repo, sha, evidence)
        except ValueError as exc:
            if "selection plan" not in str(exc):
                raise
        else:
            raise Failure("missing selection plan accepted")
        with patch.object(gate, "planned_boots", return_value=({"pc98", "powermac"}, "distribution")):
            if not gate.verify(repo, sha, dict(evidence, boots=[])):
                raise Failure("empty machine boot evidence accepted")
            verify_verdict(gate, repo, sha, evidence, run, artifacts, verify_boot)

        def docs_verdict(docs_artifacts):
            with patch.object(gate, "pages", return_value=docs_artifacts):
                return gate.verify(repo, sha, dict(evidence, boots=[]))

        selection_artifact(run, docs_verdict)


def verify_verdict(gate, repo, sha, evidence, run, artifacts, verify_boot):
    if gate.verify(repo, sha, evidence):
        raise Failure("complete integration evidence rejected")
    if [call.args[-1] for call in verify_boot.call_args_list] != evidence["boots"]:
        raise Failure("boot evidence unchecked")
    for field, value in (("run_attempt", 3), ("id", 20), ("head_sha", "b" * 40),
                         ("status", "in_progress"), ("conclusion", "failure")):
        with patch.dict(run, {field: value}):
            try:
                gate.verify(repo, sha, evidence)
            except ValueError:
                continue
            raise Failure(f"invalid {field} accepted")
    marker = artifacts.pop()
    try:
        gate.verify(repo, sha, evidence)
    except ValueError as exc:
        if "VERIFIED required" not in str(exc):
            raise
    else:
        raise Failure("BUILT accepted for landing")
    artifacts.append(marker)
    evidence["boots"].pop()
    if not gate.verify(repo, sha, evidence):
        raise Failure("missing PowerMac boot accepted")


if __name__ == "__main__":
    main(lambda config: None, verify)
