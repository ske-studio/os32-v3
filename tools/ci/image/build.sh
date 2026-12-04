#!/usr/bin/env bash
# Runs in the disposable builder only.
set -euo pipefail
cd /src
: > /tmp/tool-paths
record() { find "$@" -print >> /tmp/tool-paths; }
for tool in build_cross build_cross_ppc; do
    prefix=/opt/cross
    if [[ $tool == build_cross_ppc ]]; then prefix=/opt/cross-ppc; fi
    "tools/ci/$tool.sh" --prefix "$prefix" --src-dir /tmp/tarballs --jobs "$(nproc)"
    record "$prefix"
done
for family in inconsolata jfdot-shinonome16; do
    python3 tools/fetch_fonts.py --family "$family" --font-dir /opt/os32/fonts
done

find /opt/os32/fonts -mindepth 1 -print >> /tmp/tool-paths

archive=ccache-4.14.1-linux-x86_64-musl-static.tar.xz
url="https://github.com/ccache/ccache/releases/download/v4.14.1/$archive"
curl -fsSL --retry 3 "$url" -o "/tmp/$archive"
checksum=fa1443c9fbea879c9bff6619d1284eda3102992e91831b9f6e546879972195cc
echo "$checksum  /tmp/$archive" | sha256sum -c -
tar -xJf "/tmp/$archive" --strip-components=1 -C /usr/local/bin --wildcards '*/ccache'
record /usr/local/bin/ccache
echo "ccache 4.14.1 $url $checksum" > /tmp/downloads.notice

rustup=https://static.rust-lang.org/rustup/archive/1.28.2/x86_64-unknown-linux-gnu/rustup-init
curl -fsSL --retry 3 "$rustup" -o /tmp/rustup-init
checksum=20a06e644b0d9bd2fbdbfd52d42540bdde820ea7df86e92e533c073da0cdd43c
echo "$checksum  /tmp/rustup-init" | sha256sum -c -
echo "rustup 1.28.2 $rustup $checksum" >> /tmp/downloads.notice
chmod +x /tmp/rustup-init
export CARGO_HOME=/opt/cargo RUSTUP_HOME=/opt/rustup
nightly=$(sed -n 's/^channel = "\(.*\)"/\1/p' rust-toolchain.toml)
/tmp/rustup-init -y --no-modify-path --profile minimal --default-toolchain "$nightly" --component rust-src
record /opt/cargo/bin /opt/rustup
export RUST_MANIFEST="https://static.rust-lang.org/dist/${nightly#nightly-}/channel-rust-nightly.toml"
curl -fsSL --retry 3 "$RUST_MANIFEST" -o /tmp/nightly.toml
checksum=$(curl -fsSL --retry 3 "$RUST_MANIFEST.sha256" | cut -d' ' -f1)
echo "$checksum  /tmp/nightly.toml" | sha256sum -c -

python3 -m venv --system-site-packages /opt/venv
/opt/venv/bin/pip install --no-cache-dir --ignore-installed --report /tmp/pip.json -r requirements.txt markdown-it-py
record /opt/venv
python3 tools/ci/image/notice.py build > /tmp/NOTICE
mv /tmp/NOTICE /usr/share/doc/os32-ci/NOTICE
record /usr/share/doc/os32-ci/NOTICE
LC_ALL=C sort -u -o /tmp/tool-paths /tmp/tool-paths
