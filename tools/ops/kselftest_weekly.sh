#!/usr/bin/env bash
# Run from pc98emu's checkout of the weekly target main.
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
sha=$(git -C "$root" rev-parse HEAD)
runner=(python3 -B "$root/tools/ops/kselftest_hdd.py" --main-sha "$sha" --mode weekly)
if [[ $# == 3 ]]; then
    exec "${runner[@]}" --artifact "$1" --installed-api "$2" --out "$3"
fi
if [[ $# != 2 ]]; then
    echo 'usage: kselftest_weekly.sh ARTIFACT_DIR NP21W_API NEW_OUTPUT_DIR' >&2
    echo '       kselftest_weekly.sh NEW_OUTPUT_DIR SLOT_INI' >&2
    exit 2
fi
out=$1
mkdir "$out"
out=$(realpath "$out")
(cd "$root" && tools/ci_fetch.sh --sha "$sha" --media-ancestor --dir "$out/artifacts") \
    2>&1 | tee "$out/fetch.log"
shopt -s nullglob
artifacts=("$out"/artifacts/*)
[[ ${#artifacts[@]} == 1 ]]
exec "${runner[@]}" --artifact "${artifacts[0]}" --ini "$2" --out "$out/hdd"
