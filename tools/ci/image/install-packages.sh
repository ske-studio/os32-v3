#!/usr/bin/env bash
# Compute the signed apt transaction's path delta while it runs. /transaction
# is a tmpfs; the before/after samples exclude it and all other mount contents.
set -euo pipefail
export LC_ALL=C DEBIAN_FRONTEND=noninteractive
export SNAPSHOT=https://snapshot.ubuntu.com/ubuntu/20261120T235959Z/
paths() { find / -xdev -path /transaction -prune -o -print | sort -u; }

paths > /transaction/before
dpkg-query -W -f='${db:Status-Abbrev} ${Package} ${Version} ${Architecture}\n' > /transaction/base-packages
dpkg-deb --fsys-tarfile /tmp/roots.deb | tar -xOf - --wildcards './usr/share/ca-certificates/mozilla/*.crt' > /transaction/roots.pem
chmod 755 /transaction
chmod 644 /transaction/roots.pem
echo 'Acquire::https::CaInfo "/transaction/roots.pem";' > /etc/apt/apt.conf.d/99bootstrap
# snapshot.ubuntu.com answers 502/503 in bursts (runs 47297267650, 47301504557).
echo 'Acquire::Retries "8";' >> /etc/apt/apt.conf.d/99bootstrap
rm /etc/apt/sources.list.d/ubuntu.sources
for suite in noble noble-updates noble-security; do
    echo "deb [check-valid-until=no signed-by=/usr/share/keyrings/ubuntu-archive-keyring.gpg] $SNAPSHOT $suite main universe restricted multiverse"
done > /etc/apt/sources.list
# One 503 after the retries discards the whole transaction (run 47312748482:
# 312 of 313 MB fetched in 54 minutes, then failed). Repeat the fetch; archives
# already downloaded stay in /var/cache/apt/archives within this RUN.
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
rm /etc/apt/apt.conf.d/99bootstrap
paths > /transaction/after
{
    comm -23 /transaction/before /transaction/after | sed 's/^/-/'
    comm -13 /transaction/before /transaction/after | sed 's/^/+/'
} | gzip -n > /usr/share/doc/os32-ci/apt-changes.gz
