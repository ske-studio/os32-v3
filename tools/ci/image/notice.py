"""Write provenance from the signed Ubuntu index and verified builder inputs."""
import hashlib
import json
import os
import re
import runpy
import subprocess
import sys
import tomllib
from pathlib import Path


def apt_notice():
    installed = subprocess.check_output([
        "dpkg-query", "-W", "-f=${db:Status-Abbrev} ${Package} ${Version} ${Architecture}\n"
    ], text=True)
    installed += Path("/transaction/base-packages").read_text()
    records = sorted({tuple(row.split()[1:]) for row in installed.splitlines() if row.startswith("ii ")})
    result = subprocess.check_output(["apt-cache", "show"] + [
        f"{name}={version}" for name, version, _ in records
    ], text=True)
    lookup = {}
    for paragraph in result.strip().split("\n\n"):
        fields = dict(line.split(": ", 1) for line in paragraph.splitlines()
                      if line and not line[0].isspace() and ": " in line)
        if "Filename" in fields and re.fullmatch("[0-9a-f]{64}", fields.get("SHA256", "")):
            lookup[fields["Package"], fields["Version"], fields["Architecture"]] = (
                fields["Filename"], fields["SHA256"])
    for name, version, arch in records:
        filename, checksum = lookup[name, version, arch]
        print(name, version, arch, os.environ["SNAPSHOT"] + filename, checksum)


def build_notice():
    root = Path("/src")
    print("OS32 CI image build sources", os.environ["REVISION"])
    recipe = (root / "tools/ci/image/Dockerfile").read_text()
    base = re.search(r"^FROM (ubuntu:[^ ]+) AS ubuntu$", recipe, re.M)[1]
    print("Ubuntu 24.04", base, "https://hub.docker.com/_/ubuntu")
    bootstrap = re.search(r"^ADD --checksum=sha256:([0-9a-f]{64}) (https://[^ ]+) /roots.deb$", recipe, re.M)
    print("Bootstrap CA archive", bootstrap[2], bootstrap[1], "tools/ci/image/install-packages.sh")
    print(Path("/usr/share/doc/os32-ci/NOTICE").read_text(), end="")
    for script in ("tools/ci/build_cross.sh", "tools/ci/build_cross_ppc.sh"):
        print(script, os.environ["REVISION"])
    # Read only the version/URL/hash assignments shared by the two builders.
    variables = {}
    for line in (root / "tools/ci/build_cross.sh").read_text().splitlines():
        match = re.fullmatch(r"(\w+_(?:VER|TAR|URL|SHA256))=(.*)", line)
        if match:
            variables[match[1]] = re.sub(r"\$\{(\w+)\}", lambda m: variables[m[1]], match[2].strip('"'))
    for name in ("BINUTILS", "GCC", "NEWLIB"):
        print(name, *(variables[name + "_" + field] for field in ("VER", "URL", "SHA256")))
    fonts = runpy.run_path(str(root / "tools/fetch_fonts.py"))
    for name, version in (("INCONSOLATA_ZIP", "3.000"), ("OFL", "3.000"), ("JFDOT_ZIP", "20150527")):
        print(name, version, fonts[name + "_URL"], fonts[name + "_SHA256"], "tools/fetch_fonts.py")
    for item in json.loads(Path("/tmp/pip.json").read_text())["install"]:
        source = item["download_info"]
        print("pip", item["metadata"]["name"], item["metadata"]["version"],
              source["url"], source["archive_info"]["hashes"]["sha256"])
    manifest = Path("/tmp/nightly.toml")
    data = tomllib.loads(manifest.read_text())
    print("Rust manifest", os.environ["RUST_MANIFEST"], hashlib.sha256(manifest.read_bytes()).hexdigest())
    for name in ("rustc", "cargo", "rust-std", "rust-src"):
        pkg = data["pkg"][name]
        target = pkg["target"]["*" if name == "rust-src" else "x86_64-unknown-linux-gnu"]
        print(name, pkg["version"], target["xz_url"], target["xz_hash"])
    for line in Path("/tmp/downloads.notice").read_text().splitlines():
        print(line)
    print("Install recipe tools/ci/image/build.sh", os.environ["REVISION"])


if __name__ == "__main__":
    (apt_notice if sys.argv[1] == "apt" else build_notice)()
