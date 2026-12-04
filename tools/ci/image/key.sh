#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
list=tools/ci/image/inputs.txt
sort -cu "$list"
# A context is always a newly-created directory, never an overlay on the checkout.
if [[ $# == 1 ]]; then mkdir -- "$1"; elif [[ $# != 0 ]]; then exit 2; fi
while IFS= read -r path; do
    [[ "$path" =~ ^[a-zA-Z0-9_./-]+$ && "$path" != /* && "$path" != *..* && ! -L "$path" && -f "$path" ]] || exit 1
    [[ "/$path" != */.* && "$(realpath --relative-to="$PWD" -- "$path")" == "$path" ]] || exit 1
    if [[ $# == 1 ]]; then cp --parents -- "$path" "$1/" || exit 1; fi
    sha256sum -- "$path" || exit 1
done < "$list" | sha256sum | sed -E 's/^([0-9a-f]{64})  -$/env-\1/'
