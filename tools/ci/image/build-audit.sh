#!/usr/bin/env bash
set -euo pipefail
dir=tools/ci/image
context="$RUNNER_TEMP/os32-image-context"
tag=$("$dir/key.sh" "$context")
args=(--platform linux/amd64 --build-arg "REVISION=$GITHUB_SHA" -f "$context/$dir/Dockerfile")
docker build "${args[@]}" --target packages --tag os32-ci:packages "$context"
docker image inspect os32-ci:packages > "$RUNNER_TEMP/packages.json"
docker build "${args[@]}" --target inventory -o "type=local,dest=$RUNNER_TEMP/inventory" "$context"
docker build "${args[@]}" --tag "os32-ci:$tag" "$context"
id=$(docker image inspect --format '{{.Id}}' "os32-ci:$tag")
echo "$id" > "$RUNNER_TEMP/runtime.id"
docker image inspect -f 'image={{.Id}} expanded bytes={{.Size}}' "$id"
docker run --rm --network none -v "$PWD:/src:ro" "$id" bash "/src/$dir/smoke.sh"
docker run --rm --network none "$id" cat /usr/share/doc/os32-ci/NOTICE > "$RUNNER_TEMP/inventory/NOTICE"
docker image save -o "$RUNNER_TEMP/runtime.tar" "$id"
python3 "$dir/audit.py" "$RUNNER_TEMP/runtime.tar" "$id" "$RUNNER_TEMP/packages.json" \
    "$dir/allow.txt" "$RUNNER_TEMP/inventory"
echo "checked tag=$tag id=$id"
