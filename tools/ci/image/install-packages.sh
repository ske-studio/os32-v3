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
apt-get update --error-on=any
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
