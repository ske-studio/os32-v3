"""Find a verified integration push covering this exact main update."""
import os
import sys

from land_gate import api, eligible, number, pages, planned_boots


def candidate(repo, sha, previous):
    base = f"repos/{repo}/actions"
    workflow = number(api(f"{base}/workflows/restructure-build.yml")["id"])
    runs = pages(f"{base}/workflows/{workflow}/runs", "workflow_runs",
                 dict(head_sha=sha, event="push", exclude_pull_requests="true"))
    for run in runs:
        if not eligible(run, repo, sha, workflow, "wt/int-"):
            continue
        rid, attempt = number(run["id"]), number(run["run_attempt"])
        endpoint = f"{base}/runs/{rid}"
        try:
            artifacts = pages(f"{endpoint}/artifacts", "artifacts", {})
            # collect validates all required job results before publishing VERIFIED.
            planned_boots(base, run, artifacts, previous=previous)
            latest = api(endpoint)
            if (eligible(latest, repo, sha, workflow, "wt/int-")
                    and latest["run_attempt"] == attempt):
                return rid
        except Exception as error:
            print(f"Cannot reuse run {rid}: {error}", file=sys.stderr)


if __name__ == "__main__":
    rid = candidate(os.environ["GITHUB_REPOSITORY"], os.environ["GITHUB_SHA"],
                    os.environ["OS32_CI_BASE"])
    if rid:
        print(f"candidate={rid}")
