#!/usr/bin/env bash
# Compute the signed apt transaction's path delta while it runs. /transaction
# is a tmpfs; the before/after samples exclude it and all other mount contents.
# Packages come from the base image's own signed Ubuntu sources.
set -euo pipefail
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
paths() { find / -xdev -path /transaction -prune -o -print | sort -u; }

paths > /transaction/before
dpkg-query -W -f='${db:Status-Abbrev} ${Package} ${Version} ${Architecture}\n' > /transaction/base-packages
chmod 755 /transaction
# A fetch error discards the transaction; repeat it and keep what was fetched.
again() {
    local attempt
    for attempt in 1 2 3 4 5 6; do
        if "$@"; then return 0; fi
        echo "apt attempt $attempt failed" >&2
        sleep 60
    done
    return 1
}
again apt-get update --error-on=any
again xargs -a /tmp/packages apt-get install -y --no-install-recommends --download-only
xargs -a /tmp/packages apt-get install -y --no-install-recommends
mkdir -p /usr/share/doc/os32-ci
python3 /tmp/notice.py apt > /usr/share/doc/os32-ci/NOTICE
rm -rf /var/lib/apt/lists/*
paths > /transaction/after
{
    comm -23 /transaction/before /transaction/after | sed 's/^/-/'
    comm -13 /transaction/before /transaction/after | sed 's/^/+/'
} | gzip -n > /usr/share/doc/os32-ci/apt-changes.gz
